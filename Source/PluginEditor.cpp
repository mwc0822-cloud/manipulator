#include "PluginEditor.h"
namespace {
const auto bg=juce::Colour(0xff10151b), panel=juce::Colour(0xff1a222c),
           line=juce::Colour(0xff35414d), ink=juce::Colour(0xffeff5f5),
           muted=juce::Colour(0xff9aabb7), cyan=juce::Colour(0xff64e4cb),
           orange=juce::Colour(0xffffb77d);
}
FormShiftLook::FormShiftLook() {
    setColour(juce::Slider::textBoxTextColourId,ink);
    setColour(juce::Slider::textBoxBackgroundColourId,bg);
    setColour(juce::Slider::textBoxOutlineColourId,line);
    setColour(juce::Slider::textBoxHighlightColourId,cyan.withAlpha(0.25f));
}
void FormShiftLook::drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float v,float start,float end,juce::Slider& s) {
    auto bounds=juce::Rectangle<float>(float(x),float(y),float(w),float(h)).reduced(8);
    const float radius=std::min(bounds.getWidth(),bounds.getHeight())*0.5f-3;
    const auto centre=bounds.getCentre(); const float cx=centre.x,cy=centre.y;
    const auto accent=s.getName()=="Formant"?orange:cyan;
    const float a=start+v*(end-start);
    juce::Path track, active;
    track.addCentredArc(cx,cy,radius,radius,0,start,end,true);
    const float zero=s.getMinimum()<0?float(s.valueToProportionOfLength(0)):0.f;
    const float za=start+zero*(end-start);
    active.addCentredArc(cx,cy,radius,radius,0,std::min(za,a),std::max(za,a),true);
    g.setColour(line); g.strokePath(track,juce::PathStrokeType(3.5f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    g.setColour(accent); g.strokePath(active,juce::PathStrokeType(4.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
    const float face=radius*0.78f;
    g.setColour(bg); g.fillEllipse(cx-face,cy-face,face*2,face*2);
    g.setColour(line); g.drawEllipse(cx-face,cy-face,face*2,face*2,1.3f);
    g.setColour(panel.brighter(0.12f)); g.fillEllipse(cx-face+5,cy-face+5,face*2-10,face*2-10);
    g.setColour(accent);
    g.drawLine(cx+std::sin(a)*face*0.35f,cy-std::cos(a)*face*0.35f,
               cx+std::sin(a)*face*0.83f,cy-std::cos(a)*face*0.83f,3.f);
}
FormShiftEditor::FormShiftEditor(FormShiftAudioProcessor& p):AudioProcessorEditor(&p),processor(p) {
    const char* names[]={"Transpose","Formant","Mix","Output"};
    const char* ids[]={"pitch","formant","mix","output"};
    const char* suffix[]={" st"," st"," %"," dB"};
    const double defaults[]={0,0,100,0};
    for(size_t i=0;i<knobs.size();++i) {
        auto& k=knobs[i]; k.setName(names[i]); k.setTitle(names[i]);
        k.setLookAndFeel(&look); k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);
        k.setTextBoxStyle(juce::Slider::TextBoxBelow,false,110,28);
        k.setPopupDisplayEnabled(true,false,this);
        k.setTextValueSuffix(suffix[i]);
        k.setDoubleClickReturnValue(true,defaults[i]);
        addAndMakeVisible(k);
        attachments[i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.parameters,ids[i],k);
        k.setNumDecimalPlacesToDisplay(i==0?0:i==1?2:1);
        // Override attachment display formatting, while retaining its parameter conversion.
        const auto unit=juce::String(suffix[i]);
        k.textFromValueFunction=[i,unit](double value) {
            return (i<2 && value>0 ? juce::String("+") : juce::String())
                 + juce::String(i==0?std::round(value):value,i==0?0:i==1?2:1) + unit;
        };
        k.valueFromTextFunction=[](const juce::String& value) { return value.getDoubleValue(); };
        k.setTextValueSuffix(unit);
        auto& l=labels[i]; l.setText(juce::String(names[i]).toUpperCase(),juce::dontSendNotification);
        l.setJustificationType(juce::Justification::centred); l.setColour(juce::Label::textColourId,i==1?orange:ink);
        l.setFont(juce::FontOptions(15.f,juce::Font::bold)); addAndMakeVisible(l);
    }
    setSize(640,420); setResizable(false,false);
    startTimerHz(24);
}
FormShiftEditor::~FormShiftEditor() { stopTimer(); for(auto& k:knobs) k.setLookAndFeel(nullptr); }
void FormShiftEditor::resized() {
    labels[0].setBounds(24,83,288,24); labels[1].setBounds(328,83,288,24);
    knobs[0].setBounds(62,111,212,190); knobs[1].setBounds(366,111,212,190);
    labels[2].setBounds(24,312,100,34); knobs[2].setBounds(124,303,115,104);
    labels[3].setBounds(264,312,100,34); knobs[3].setBounds(364,303,115,104);
}
void FormShiftEditor::meter(juce::Graphics& g,juce::Rectangle<float> r,float linear,const juce::String& name) {
    const float db=juce::Decibels::gainToDecibels(linear,-60.f);
    g.setColour(muted); g.setFont(juce::FontOptions(10.f));
    g.drawText(name,r.removeFromTop(13),juce::Justification::centredLeft,false);
    r.removeFromTop(3);
    g.setColour(line); g.fillRoundedRectangle(r,2);
    const float t=juce::jlimit(0.f,1.f,(db+60.f)/60.f);
    g.setColour(db>0?orange:cyan); g.fillRoundedRectangle(r.withWidth(r.getWidth()*t),2);
}
void FormShiftEditor::paint(juce::Graphics& g) {
    g.fillAll(bg);
    g.setColour(cyan); g.fillRoundedRectangle(24,23,4,35,2);
    g.setColour(ink); g.setFont(juce::FontOptions(27.f,juce::Font::bold));
    g.drawText("FormShift",37,17,230,32,juce::Justification::centredLeft);
    g.setColour(muted); g.setFont(juce::FontOptions(11.f));
    g.drawText("PITCH / FORMANT PROCESSOR",39,50,260,14,juce::Justification::centredLeft);
    g.setColour(ink); g.setFont(juce::FontOptions(13.f));
    const double rate=processor.getSampleRate();
    const auto status=rate>0?juce::String(1000.0*processor.getLatencySamples()/rate,1)+" ms DSP":"Waiting for audio";
    g.drawText(status,395,25,220,28,juce::Justification::centredRight);
    g.setColour(panel); g.fillRoundedRectangle(24,78,288,220,12); g.fillRoundedRectangle(328,78,288,220,12);
    g.setColour(line); g.drawHorizontalLine(309,24,616);
    meter(g,{498,328,118,25},processor.inputPeak.load(std::memory_order_relaxed),"IN");
    meter(g,{498,366,118,25},processor.outputPeak.load(std::memory_order_relaxed),"OUT");
}
