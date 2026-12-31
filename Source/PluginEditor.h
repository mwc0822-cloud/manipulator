#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
class FormShiftLook final : public juce::LookAndFeel_V4 {
public:
    FormShiftLook();
    void drawRotarySlider(juce::Graphics&,int,int,int,int,float,float,float,juce::Slider&) override;
};
class FormShiftEditor final : public juce::AudioProcessorEditor,private juce::Timer {
public:
    explicit FormShiftEditor(FormShiftAudioProcessor&);
    ~FormShiftEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override { repaint(490,318,getWidth()-490,getHeight()-318); }
    void meter(juce::Graphics&,juce::Rectangle<float>,float,const juce::String&);
    FormShiftAudioProcessor& processor;
    FormShiftLook look;
    std::array<juce::Slider,4> knobs;
    std::array<juce::Label,4> labels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>,4> attachments;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormShiftEditor)
};
