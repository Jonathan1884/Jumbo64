#include "runtime_api.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointF>
#include <QLibrary>
#include <QMutex>
#include <QMutexLocker>
#include <QVector>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <limits>

namespace jumbo64::ui {
namespace {
constexpr unsigned SDL_INIT_AUDIO_VALUE = 0x00000010u;
constexpr unsigned SDL_INIT_GAMEPAD_VALUE = 0x00002000u;
constexpr unsigned SDL_EVENT_GAMEPAD_ADDED_VALUE = 0x653u;
constexpr unsigned SDL_EVENT_GAMEPAD_REMOVED_VALUE = 0x654u;
using SDL_JoystickID = unsigned int;
using SDL_Gamepad = void;
using SDL_bool = bool;
using SDL_EventFilter = SDL_bool (*)(void*, void*);

enum SDL_GamepadButton : int {
    BUTTON_SOUTH=0, BUTTON_EAST, BUTTON_WEST, BUTTON_NORTH, BUTTON_BACK,
    BUTTON_GUIDE, BUTTON_START, BUTTON_LEFT_STICK, BUTTON_RIGHT_STICK,
    BUTTON_LEFT_SHOULDER, BUTTON_RIGHT_SHOULDER, BUTTON_DPAD_UP,
    BUTTON_DPAD_DOWN, BUTTON_DPAD_LEFT, BUTTON_DPAD_RIGHT,
    BUTTON_MISC1, BUTTON_RIGHT_PADDLE1, BUTTON_LEFT_PADDLE1,
    BUTTON_RIGHT_PADDLE2, BUTTON_LEFT_PADDLE2, BUTTON_TOUCHPAD, BUTTON_MISC2, BUTTON_MISC3, BUTTON_MISC4, BUTTON_MISC5, BUTTON_MISC6
};
enum SDL_GamepadAxis : int { AXIS_LEFTX=0, AXIS_LEFTY, AXIS_RIGHTX, AXIS_RIGHTY, AXIS_LEFT_TRIGGER, AXIS_RIGHT_TRIGGER };

QString appLibraryPath(const QString& file) {
    const QString base = QCoreApplication::applicationDirPath();
    const QString nested = QDir(base).filePath(QStringLiteral("syslib/") + file);
    if (QDir::isAbsolutePath(nested) && QFileInfo::exists(nested)) return nested;
    const QString beside = QDir(base).filePath(file);
    if (QFileInfo::exists(beside)) return beside;
    return nested;
}

QString direction(double x, double y) {
    const double magnitude = std::hypot(x, y);
    if (magnitude < 0.85) return {};
    double degrees = std::atan2(y, x) * 180.0 / 3.14159265358979323846;
    if (degrees < 0) degrees += 360.0;
    const int sector = static_cast<int>(std::floor((degrees + 22.5) / 45.0)) % 8;
    static const char* names[] = {"Right","Up-Right","Up","Up-Left","Left","Down-Left","Down","Down-Right"};
    return QString::fromLatin1(names[sector]);
}
}

struct SdlGamepads::Impl {
    QLibrary library{appLibraryPath(QStringLiteral("SDL3.dll"))};
    using InitFn = bool (*)(unsigned);
    using QuitFn = void (*)(unsigned);
    using GetGamepadsFn = SDL_JoystickID* (*)(int*);
    using OpenFn = SDL_Gamepad* (*)(SDL_JoystickID);
    using CloseFn = void (*)(SDL_Gamepad*);
    using NameFn = const char* (*)(SDL_Gamepad*);
    using ButtonFn = bool (*)(SDL_Gamepad*, int);
    using AxisFn = short (*)(SDL_Gamepad*, int);
    using PumpFn = void (*)();
    using FreeFn = void (*)(void*);
    using AddWatchFn = bool (*)(SDL_EventFilter, void*);
    using RemoveWatchFn = void (*)(SDL_EventFilter, void*);
    InitFn init{}; QuitFn quit{}; GetGamepadsFn getGamepads{}; OpenFn open{};
    CloseFn close{}; NameFn name{}; ButtonFn button{}; AxisFn axis{};
    PumpFn pump{}; FreeFn freeMem{}; AddWatchFn addWatch{}; RemoveWatchFn removeWatch{};
    QHash<SDL_JoystickID, SDL_Gamepad*> pads;
    QString error;
    bool initialized{};
    std::atomic_bool devicesDirty{true};

    static SDL_bool eventWatch(void* userdata, void* event) {
        auto* self = static_cast<Impl*>(userdata);
        if (!self || !event) return 1;
        unsigned type{};
        std::memcpy(&type, event, sizeof(type));
        if (type == SDL_EVENT_GAMEPAD_ADDED_VALUE || type == SDL_EVENT_GAMEPAD_REMOVED_VALUE)
            self->devicesDirty.store(true, std::memory_order_relaxed);
        return 1;
    }
    template<class T> bool resolve(T& target, const char* symbol) {
        target = reinterpret_cast<T>(library.resolve(symbol));
        if (!target) { error = QStringLiteral("SDL3.dll is missing required symbol: ") + QString::fromLatin1(symbol); return false; }
        return true;
    }
    bool load() {
        if (!library.load()) { error = library.errorString(); return false; }
        if (!resolve(init,"SDL_InitSubSystem") || !resolve(quit,"SDL_QuitSubSystem") ||
            !resolve(getGamepads,"SDL_GetGamepads") || !resolve(open,"SDL_OpenGamepad") ||
            !resolve(close,"SDL_CloseGamepad") || !resolve(name,"SDL_GetGamepadName") ||
            !resolve(button,"SDL_GetGamepadButton") || !resolve(axis,"SDL_GetGamepadAxis") ||
            !resolve(pump,"SDL_PumpEvents") || !resolve(freeMem,"SDL_free") ||
            !resolve(addWatch,"SDL_AddEventWatch") || !resolve(removeWatch,"SDL_RemoveEventWatch")) return false;
        if (!init(SDL_INIT_GAMEPAD_VALUE)) { error = QStringLiteral("SDL_InitSubSystem(SDL_INIT_GAMEPAD) failed"); return false; }
        initialized = true;
        addWatch(&Impl::eventWatch, this);
        refresh();
        return true;
    }
    void refresh() {
        if (!initialized || !devicesDirty.exchange(false, std::memory_order_relaxed)) return;
        int count = 0;
        SDL_JoystickID* ids = getGamepads(&count);
        QHash<SDL_JoystickID, bool> present;
        for (int i=0; ids && i<count; ++i) {
            present.insert(ids[i], true);
            if (!pads.contains(ids[i])) {
                if (auto* pad = open(ids[i])) pads.insert(ids[i], pad);
            }
        }
        if (ids) freeMem(ids);
        for (auto it=pads.begin(); it!=pads.end();) {
            if (!present.contains(it.key())) { close(it.value()); it=pads.erase(it); }
            else ++it;
        }
    }
    ~Impl() {
        if (initialized) {
            removeWatch(&Impl::eventWatch, this);
            for (auto* pad : pads) close(pad);
            pads.clear();
            quit(SDL_INIT_GAMEPAD_VALUE);
        }
        if (library.isLoaded()) library.unload();
    }
};

SdlGamepads& SdlGamepads::instance() { static SdlGamepads value; return value; }
SdlGamepads::SdlGamepads() : d_(std::make_unique<Impl>()) { d_->load(); }
SdlGamepads::~SdlGamepads() = default;
bool SdlGamepads::available() const { return d_->initialized; }
QString SdlGamepads::errorString() const { return d_->error; }

QStringList SdlGamepads::deviceNames() {
    QStringList result;
    if (!d_->initialized) return result;
    d_->pump(); d_->refresh();
    for (auto it=d_->pads.cbegin(); it!=d_->pads.cend(); ++it) {
        const char* raw=d_->name(it.value());
        result << QStringLiteral("SDL: %1 [%2]").arg(QString::fromUtf8(raw ? raw : "Gamepad")).arg(it.key());
    }
    return result;
}

QHash<QString,double> SdlGamepads::levels() {
    QHash<QString,double> out;
    if (!d_->initialized) return out;
    d_->pump(); d_->refresh();
    const auto setMax=[&](const QString& key,double value){ out[key]=std::max(out.value(key),std::clamp(value,0.0,1.0)); };
    for (auto it=d_->pads.cbegin(); it!=d_->pads.cend(); ++it) {
        SDL_Gamepad* p=it.value();
        const auto pressed=[&](int b,const char* name){ if(d_->button(p,b)) setMax(QString::fromLatin1(name),1.0); };
        pressed(BUTTON_SOUTH,"A"); pressed(BUTTON_EAST,"B"); pressed(BUTTON_WEST,"X"); pressed(BUTTON_NORTH,"Y");
        pressed(BUTTON_START,"Start"); pressed(BUTTON_BACK,"Z"); pressed(BUTTON_GUIDE,"Guide");
        pressed(BUTTON_MISC1,"Misc 1"); pressed(BUTTON_MISC2,"Misc 2");
        pressed(BUTTON_RIGHT_PADDLE1,"Right Paddle 1"); pressed(BUTTON_LEFT_PADDLE1,"Left Paddle 1");
        pressed(BUTTON_RIGHT_PADDLE2,"Right Paddle 2"); pressed(BUTTON_LEFT_PADDLE2,"Left Paddle 2");
        pressed(BUTTON_TOUCHPAD,"Touchpad"); pressed(BUTTON_MISC3,"Misc 3"); pressed(BUTTON_MISC4,"Misc 4");\n        pressed(BUTTON_MISC5,"Misc 5"); pressed(BUTTON_MISC6,"Misc 6");
        pressed(BUTTON_LEFT_SHOULDER,"LB"); pressed(BUTTON_RIGHT_SHOULDER,"RB");
        pressed(BUTTON_LEFT_STICK,"L3"); pressed(BUTTON_RIGHT_STICK,"R3");
        pressed(BUTTON_DPAD_UP,"D-pad Up"); pressed(BUTTON_DPAD_DOWN,"D-pad Down");
        pressed(BUTTON_DPAD_LEFT,"D-pad Left"); pressed(BUTTON_DPAD_RIGHT,"D-pad Right");
        const auto axis=[&](int a){ const double v=d_->axis(p,a)/32767.0; return std::clamp(v,-1.0,1.0); };
        const double lx=axis(AXIS_LEFTX), ly=-axis(AXIS_LEFTY), rx=axis(AXIS_RIGHTX), ry=-axis(AXIS_RIGHTY);
        for (const auto& pair : {qMakePair(QStringLiteral("Left Stick"),QPointF(lx,ly)),qMakePair(QStringLiteral("Right Stick"),QPointF(rx,ry))}) {
            const QString prefix=pair.first; const double x=pair.second.x(), y=pair.second.y();
            setMax(prefix+" X+",std::max(0.0,x)); setMax(prefix+" X-",std::max(0.0,-x));
            setMax(prefix+" Y-",std::max(0.0,y)); setMax(prefix+" Y+",std::max(0.0,-y));
            const QString dir=direction(x,y); if(!dir.isEmpty()) setMax(prefix+" "+dir,std::hypot(x,y));
        }
        setMax("Left Trigger",std::max(0.0,axis(AXIS_LEFT_TRIGGER)));
        setMax("Right Trigger",std::max(0.0,axis(AXIS_RIGHT_TRIGGER)));
    }
    return out;
}

QString SdlGamepads::firstActiveInput(double threshold) {
    const auto values=levels();
    static const QStringList priority={"A","B","X","Y","Start","Z","LB","RB","D-pad Up","D-pad Down","D-pad Left","D-pad Right",
        "Left Stick Up","Left Stick Down","Left Stick Left","Left Stick Right","Right Stick Up","Right Stick Down","Right Stick Left","Right Stick Right","Left Trigger","Right Trigger"};
    for(const auto& key:priority) if(values.value(key)>threshold) return key;
    for(auto it=values.cbegin();it!=values.cend();++it) if(it.value()>threshold) return it.key();
    return {};
}

// SDL3 audio stream API. SDL_AudioSpec is the stable SDL3 three-field format descriptor.
struct SdlAudioOutput::Impl {
    struct AudioSpec { unsigned short format; int channels; int freq; };
    using AudioStream = void;
    using OpenStream = AudioStream* (*)(unsigned, const AudioSpec*, void*, void*);
    using ResumeStream = bool (*)(AudioStream*);
    using PutData = bool (*)(AudioStream*, const void*, int);
    using DestroyStream = void (*)(AudioStream*);
    using GetQueued = int (*)(AudioStream*);
    using FlushStream = bool (*)(AudioStream*);
    using InitFn = bool (*)(unsigned);
    using QuitFn = void (*)(unsigned);
    using GetErrorFn = const char* (*)();
    QLibrary library{appLibraryPath(QStringLiteral("SDL3.dll"))};
    OpenStream openStream{}; ResumeStream resume{}; PutData put{}; DestroyStream destroy{};
    GetQueued queued{}; FlushStream flush{}; InitFn init{}; QuitFn quit{}; GetErrorFn getError{};
    AudioStream* stream{}; QString error; bool initialized{};
    template<class T> bool resolve(T& p,const char* n) {
        p=reinterpret_cast<T>(library.resolve(n));
        if(!p){error=QStringLiteral("SDL3.dll is missing required audio symbol: ")+QString::fromLatin1(n);return false;}
        return true;
    }
    bool load() {
        if(!library.load()){error=library.errorString();return false;}
        return resolve(init,"SDL_InitSubSystem")&&resolve(quit,"SDL_QuitSubSystem")&&
            resolve(openStream,"SDL_OpenAudioDeviceStream")&&resolve(resume,"SDL_ResumeAudioStreamDevice")&&
            resolve(put,"SDL_PutAudioStreamData")&&resolve(destroy,"SDL_DestroyAudioStream")&&
            resolve(queued,"SDL_GetAudioStreamQueued")&&resolve(flush,"SDL_FlushAudioStream")&&
            resolve(getError,"SDL_GetError");
    }
    void close() noexcept {
        if(stream){destroy(stream);stream=nullptr;}
        if(initialized){quit(SDL_INIT_AUDIO_VALUE);initialized=false;}
        if(library.isLoaded())library.unload();
    }
    ~Impl(){close();}
};

SdlAudioOutput& SdlAudioOutput::instance(){static SdlAudioOutput value;return value;}
SdlAudioOutput::SdlAudioOutput():d_(std::make_unique<Impl>()){}
SdlAudioOutput::~SdlAudioOutput()=default;
bool SdlAudioOutput::start(int rate,int channels){
    stop(); d_->error.clear();
    if(channels!=1&&channels!=2){d_->error="SDL3 audio supports mono or stereo PCM";return false;}
    if(!d_->load())return false;
    if(!d_->init(SDL_INIT_AUDIO_VALUE)){const char* e=d_->getError();d_->error=QString::fromUtf8(e?e:"SDL audio initialization failed");return false;}
    d_->initialized=true;
    Impl::AudioSpec spec{0x8010u,channels,rate}; // SDL_AUDIO_S16, native little-endian on supported Windows builds.
    d_->stream=d_->openStream(0xFFFFFFFFu,&spec,nullptr,nullptr);
    if(!d_->stream){const char* e=d_->getError();d_->error=QString::fromUtf8(e?e:"SDL_OpenAudioDeviceStream failed");d_->close();return false;}
    if(!d_->resume(d_->stream)){const char* e=d_->getError();d_->error=QString::fromUtf8(e?e:"SDL_ResumeAudioStreamDevice failed");d_->close();return false;}
    return true;
}
void SdlAudioOutput::stop() noexcept{if(d_)d_->close();}
bool SdlAudioOutput::isOpen()const noexcept{return d_&&d_->stream;}
QString SdlAudioOutput::errorString()const{return d_->error;}
bool SdlAudioOutput::submit(const QVector<short>& pcm){
    if(!isOpen()||pcm.isEmpty())return false;
    const qsizetype bytes=pcm.size()*static_cast<qsizetype>(sizeof(short));
    if(bytes>std::numeric_limits<int>::max())return false;
    return d_->put(d_->stream,pcm.constData(),static_cast<int>(bytes));
}

// OpenAL 1.1 ABI declarations; all entry points are resolved from OpenAL Soft.
namespace {
using ALboolean=char; using ALchar=char; using ALint=int; using ALuint=unsigned;
using ALsizei=int; using ALenum=int; using ALvoid=void; using ALCdevice=void; using ALCcontext=void;
constexpr ALenum AL_FORMAT_MONO16=0x1101, AL_FORMAT_STEREO16=0x1103;
constexpr ALenum AL_BUFFERS_PROCESSED=0x1016, AL_SOURCE_STATE=0x1010, AL_PLAYING=0x1012;
}
struct OpenALOutput::Impl {
    QLibrary library{appLibraryPath(QStringLiteral("soft_oal.dll"))};
    using OpenDevice=ALCdevice* (*)(const char*);
    using CloseDevice=ALboolean (*)(ALCdevice*);
    using CreateContext=ALCcontext* (*)(ALCdevice*,const ALint*);
    using DestroyContext=void (*)(ALCcontext*);
    using MakeCurrent=ALboolean (*)(ALCcontext*);
    using GenSources=void (*)(ALsizei,ALuint*);
    using DeleteSources=void (*)(ALsizei,const ALuint*);
    using GenBuffers=void (*)(ALsizei,ALuint*);
    using DeleteBuffers=void (*)(ALsizei,const ALuint*);
    using BufferData=void (*)(ALuint,ALenum,const ALvoid*,ALsizei,ALsizei);
    using SourceQueue=void (*)(ALuint,ALsizei,const ALuint*);
    using SourceUnqueue=void (*)(ALuint,ALsizei,ALuint*);
    using SourcePlay=void (*)(ALuint);
    using SourceStop=void (*)(ALuint);
    using GetSourcei=void (*)(ALuint,ALenum,ALint*);
    OpenDevice openDevice{}; CloseDevice closeDevice{}; CreateContext createContext{}; DestroyContext destroyContext{};
    MakeCurrent makeCurrent{}; GenSources genSources{}; DeleteSources deleteSources{}; GenBuffers genBuffers{};
    DeleteBuffers deleteBuffers{}; BufferData bufferData{}; SourceQueue sourceQueue{}; SourceUnqueue sourceUnqueue{};
    SourcePlay sourcePlay{}; SourceStop sourceStop{}; GetSourcei getSourcei{};
    ALCdevice* device{}; ALCcontext* context{}; ALuint source{}; QVector<ALuint> buffers; QVector<ALuint> allBuffers;
    QString error; int sampleRate{44100}; int channels{2};
    template<class T> bool resolve(T& p,const char* n){p=reinterpret_cast<T>(library.resolve(n));if(!p){error=QStringLiteral("soft_oal.dll missing symbol: ")+n;return false;}return true;}
    bool load(){
        if(!library.load()){error=library.errorString();return false;}
        return resolve(openDevice,"alcOpenDevice")&&resolve(closeDevice,"alcCloseDevice")&&
          resolve(createContext,"alcCreateContext")&&resolve(destroyContext,"alcDestroyContext")&&
          resolve(makeCurrent,"alcMakeContextCurrent")&&resolve(genSources,"alGenSources")&&
          resolve(deleteSources,"alDeleteSources")&&resolve(genBuffers,"alGenBuffers")&&
          resolve(deleteBuffers,"alDeleteBuffers")&&resolve(bufferData,"alBufferData")&&
          resolve(sourceQueue,"alSourceQueueBuffers")&&resolve(sourceUnqueue,"alSourceUnqueueBuffers")&&
          resolve(sourcePlay,"alSourcePlay")&&resolve(sourceStop,"alSourceStop")&&resolve(getSourcei,"alGetSourcei");
    }
    ~Impl(){close();}
    void close() noexcept {
        if(context){ if(source){sourceStop(source);ALint queued=0;getSourcei(source,0x1015,&queued);while(queued-->0){ALuint b{};sourceUnqueue(source,1,&b);}deleteSources(1,&source);source=0;}
            if(!allBuffers.isEmpty())deleteBuffers(allBuffers.size(),allBuffers.constData());
            makeCurrent(nullptr);destroyContext(context);context=nullptr; }
        if(device){closeDevice(device);device=nullptr;}
        if(library.isLoaded())library.unload();
        buffers.clear();allBuffers.clear();
    }
};

OpenALOutput& OpenALOutput::instance(){static OpenALOutput value;return value;}
OpenALOutput::OpenALOutput():d_(std::make_unique<Impl>()){}
OpenALOutput::~OpenALOutput()=default;
bool OpenALOutput::start(int rate,int channels){
    stop(); d_->error.clear(); if(channels!=1&&channels!=2){d_->error="OpenAL output supports mono or stereo PCM";return false;}
    if(!d_->load())return false;
    d_->device=d_->openDevice(nullptr); if(!d_->device){d_->error="alcOpenDevice failed";return false;}
    d_->context=d_->createContext(d_->device,nullptr); if(!d_->context||!d_->makeCurrent(d_->context)){d_->error="OpenAL context creation/current failed";d_->close();return false;}
    d_->sampleRate=rate;d_->channels=channels;d_->genSources(1,&d_->source);d_->buffers.resize(4);d_->genBuffers(d_->buffers.size(),d_->buffers.data());d_->allBuffers=d_->buffers;
    if(!d_->source){d_->error="alGenSources failed";d_->close();return false;}
    return true;
}
void OpenALOutput::stop() noexcept {if(d_)d_->close();}
bool OpenALOutput::isOpen()const noexcept{return d_&&d_->context&&d_->source;}
QString OpenALOutput::errorString()const{return d_->error;}
bool OpenALOutput::submit(const QVector<short>& pcm){
    if(!isOpen()||pcm.isEmpty())return false;
    ALint processed=0;d_->getSourcei(d_->source,AL_BUFFERS_PROCESSED,&processed);
    while(processed-->0){ALuint b{};d_->sourceUnqueue(d_->source,1,&b);d_->buffers.push_back(b);}
    if(d_->buffers.isEmpty())return false;
    const ALuint buffer=d_->buffers.takeFirst();
    const ALenum format=d_->channels==1?AL_FORMAT_MONO16:AL_FORMAT_STEREO16;
    d_->bufferData(buffer,format,pcm.constData(),static_cast<ALsizei>(pcm.size()*sizeof(short)),d_->sampleRate);
    d_->sourceQueue(d_->source,1,&buffer);
    ALint state=0;d_->getSourcei(d_->source,AL_SOURCE_STATE,&state);if(state!=AL_PLAYING)d_->sourcePlay(d_->source);
    return true;
}
} // namespace jumbo64::ui
