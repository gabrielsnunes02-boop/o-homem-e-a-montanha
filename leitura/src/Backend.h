#pragma once

// O que a interface precisa do computador: relogio, teclado MIDI e som.
// No Windows e o PianoHost (WinBackend); nos testes, uma simulacao.

#include <cstdint>
#include <string>
#include <vector>

struct KeyEvent { int midi; bool on; double time; };
struct Cue { double time; uint8_t status, d1, d2; };  // nota que o app toca
struct Click { double time; bool accent; };           // metronomo

struct Backend {
    virtual ~Backend() = default;
    virtual double now() = 0;
    virtual std::vector<KeyEvent> events() = 0;       // teclas desde a ultima chamada
    virtual void press(int midi, bool on) = 0;        // tecla clicada na tela
    virtual void play(std::vector<Cue> cues, std::vector<Click> clicks) = 0;
    virtual void add(std::vector<Cue> cues, std::vector<Click> clicks) = 0;  // continua o que ja esta tocando
    virtual void stop() = 0;
    virtual double outputDelay() = 0;                 // segundos entre agendar e ouvir
    virtual std::string midiStatus() = 0;             // "" = nenhum teclado
    virtual std::string audioStatus() = 0;            // "" = sem som
    virtual std::string problem() = 0;                // o que impede som ou teclado, em palavras ("" = nada)
    virtual bool soundLoading() = 0;
    virtual std::vector<std::string> outputs() = 0;
    virtual void setAudio(const std::string& device, int bufferMs, bool exclusive) = 0;
    virtual void setInstrument(int i) = 0;            // 0 piano, 1 Rhodes
    virtual void setVolume(float v) = 0;
    virtual void reconnect() = 0;
};
