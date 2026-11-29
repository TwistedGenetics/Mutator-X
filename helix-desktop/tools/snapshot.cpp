// Headless editor snapshots (docs and UI checks without a display): creates the plugin and its editor, plays a
// held note so the genetic oscillators evolve, and writes one PNG per tab.
//   MutatorXSnapshot <out-dir> [factory preset index] [theme index]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
// (dev tool) the editor's and processor's timer callbacks are private: open them up to drive them by hand, since
// the plugin is built without modal loops (no runDispatchLoopUntil)
#define private public
#include "../src/PluginEditor.h"
#undef private
#include "../src/Theme.h"
#include <functional>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File out(argc > 1 ? juce::String(argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    out.createDirectory();
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
    p->setPlayConfigDetails(0, 2, 44100.0, 512);
    p->prepareToPlay(44100.0, 512);
    if (argc > 2) p->setCurrentProgram(juce::String(argv[2]).getIntValue());
    auto* proc = dynamic_cast<HelixProcessor*>(p.get());
    if (proc && argc > 3) proc->settings().setValue("theme", juce::String(argv[3]).getIntValue());
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditor());
    ed->setSize(HelixEditor::kW, HelixEditor::kH);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 45, (juce::uint8)100), 0);
    auto run = [&](int ms) {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32)ms;
        while (juce::Time::getMillisecondCounter() < end)
        {
            for (int k = 0; k < 3; ++k) { p->processBlock(buf, midi); midi.clear(); }   // ~35 ms of audio
            if (proc) proc->timerCallback();                                             // genetic service etc.
            if (auto* e = dynamic_cast<HelixEditor*>(ed.get()))
            {
                e->timerCallback();                                                      // displays
                if (e->light_) e->light_->timerCallback();                               // the backlit MUTATOR
            }
            juce::Thread::sleep(33);
        }
    };
    run(1500);
    auto* he = dynamic_cast<HelixEditor*>(ed.get());
    const char* names[] = {"osc", "mutator", "splice", "mitosis", "virus", "spores", "swarm", "fx", "matrix", "mix", "performer", "global"};
    for (int t = 0; t < 12; ++t)
    {
        if (he) he->showTab(t);
        run(700);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream os(out.getChildFile(juce::String("mutatorx_") + names[t] + ".png"));
        os.setPosition(0); os.truncate();
        juce::PNGImageFormat().writeImageToStream(img, os);
    }
    // Disco Mode: release the note, force it on, and grab Osc A's screen in a few styles
    if (he && proc)
    {
        std::function<mutatorx::DiscoView*(juce::Component*)> find = [&](juce::Component* c) -> mutatorx::DiscoView* {
            if (auto* d = dynamic_cast<mutatorx::DiscoView*>(c)) return d;
            for (auto* k : c->getChildren()) if (auto* d = find(k)) return d;
            return nullptr;
        };
        he->showTab(0);
        midi.addEvent(juce::MidiMessage::noteOff(1, 45), 0);
        run(300);
        if (auto* d = find(he))
        {
            for (int st : {1, 5, 14, 23})
            {
                proc->settings().setValue("discoStyle", st);
                mutatorx::MutatorLight::discoShowNow() = juce::Time::getMillisecondCounterHiRes() + 1.0;
                d->setVisible(false);
                const auto end = juce::Time::getMillisecondCounter() + 2300;
                while (juce::Time::getMillisecondCounter() < end)
                {
                    for (int k = 0; k < 3; ++k) p->processBlock(buf, midi);
                    if (he->light_) he->light_->timerCallback();
                    d->timerTick();
                    juce::Thread::sleep(33);
                }
                auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
                juce::FileOutputStream os(out.getChildFile("mutatorx_disco_" + juce::String(st) + ".png"));
                os.setPosition(0); os.truncate();
                juce::PNGImageFormat().writeImageToStream(img.getClippedImage(ed->getLocalArea(d, d->getLocalBounds())), os);
                // stop it so the next style starts from its intro
                d->hide();
            }
        }
    }
    ed.reset();
    p->releaseResources();
    return 0;
}
