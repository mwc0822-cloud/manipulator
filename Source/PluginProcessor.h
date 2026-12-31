#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/PitchFormant.h"
#include <array>
#include <atomic>
#include <vector>

class FormShiftAudioProcessor final : public juce::AudioProcessor {
public:
    FormShiftAudioProcessor();
    void prepareToPlay(double,int) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FormShift"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return double(getLatencySamples())*2.0/std::max(1.0,getSampleRate()); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;
    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float> inputPeak{0}, outputPeak{0};
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters();
private:
    void process(juce::AudioBuffer<float>&,bool bypass);
    std::array<formshift::PitchFormant,2> engine;
    std::array<std::vector<float>,2> delay;
    int delayPos=0, delayLength=0;
    juce::SmoothedValue<float,juce::ValueSmoothingTypes::Linear> pitch,formant,mix,gain,bypassMix;
    std::atomic<float>* pPitch=nullptr;
    std::atomic<float>* pFormant=nullptr;
    std::atomic<float>* pMix=nullptr;
    std::atomic<float>* pGain=nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormShiftAudioProcessor)
};
