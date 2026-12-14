#pragma once

// Configuracoes da versao PC e presets (sons salvos).
// Ficam em %APPDATA%\PianoMIDI\config.ini e %APPDATA%\PianoMIDI\presets\*.ini.

#include <string>
#include <vector>

#include "../../app/src/main/cpp/engine/DronePad.h"
#include "../../app/src/main/cpp/engine/Effects.h"

struct VelocityCurve { const char* label; float exponent; };
inline constexpr VelocityCurve kCurves[] = {
    {"Muito leve", 0.5f}, {"Leve", 0.75f}, {"Normal", 1.0f}, {"Pesado", 1.35f}, {"Muito pesado", 1.8f}};
inline const char* const kInstruments[] = {"Piano de cauda", "Rhodes", "Piano completo"};
inline const char* const kReverbNames[] = {"Sala", "Hall", "Catedral", "Plate", "Worship", "Shimmer"};
inline const char* const kKeyNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// Tudo o que um preset guarda (o som).
struct Sound {
    int instrument = 0;
    int layers = 8;
    float pianoLevel = 1.f;
    float reverb = 0.2f;        // envio de reverb do piano
    float delayPiano = 0.f;
    int curve = 2;
    int transpose = 0;
    float tuneHz = 440.f;

    std::string padPack = "Orgao Ambiente";
    int padKey = 7;              // G
    bool padFollow = false;      // tom pela nota mais grave
    int padSplit = 55;           // abaixo de G3
    DronePad::Params pad;
    float padReverb = 0.3f;
    float padDelay = 0.f;

    int reverbType = AmbienceReverb::Hall;
    AmbienceReverb::Params rev = AmbienceReverb::preset(AmbienceReverb::Hall);
    StereoDelay::Params dly;
};

// Configuracoes do aparelho (nao mudam com o preset).
struct Settings {
    Sound sound;
    std::string presetName = "Piano Solo";
    float volume = 0.8f;  // master
    std::string device;
    bool exclusive = false;
    int bufferMs = 5;
    bool lightMode = false;
    bool pcKeyboard = true;
    int bpm = 72;
    std::vector<std::wstring> padFolders;  // pacotes de pad importados
};

Settings loadSettings();
void saveSettings(const Settings& s);

struct Preset {
    std::string name;
    bool factory = false;
    Sound sound;
};
std::vector<Preset> listPresets();                 // de fabrica + do usuario
bool saveUserPreset(const std::string& name, const Sound& sound);
bool deleteUserPreset(const std::string& name);
