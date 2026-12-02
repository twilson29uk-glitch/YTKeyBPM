#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <mutex>
#include "Analyzer.h"

//==============================================================================
// Processor: audio passes straight through; a background thread does the work.
//==============================================================================
class YtProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    struct State
    {
        juce::String status = "Paste a YouTube link and press Convert";
        juce::String key = "--", camelot, bpm = "--";
        juce::File file;
        bool busy = false;
    };

    YtProcessor()
        : AudioProcessor (BusesProperties()
                              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          juce::Thread ("YT worker") {}

    ~YtProcessor() override
    {
        proc.kill();
        stopThread (3000);
    }

    static juce::File toolsDir()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("YTKeyBPM").getChildFile ("tools");
    }
    static juce::File outputDir()
    {
        return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("YTKeyBPM");
    }

    State getState() const { std::lock_guard<std::mutex> l (mtx); return state; }

    void startJob (const juce::String& u)
    {
        if (isThreadRunning()) return;
        if (! (u.startsWith ("http://") || u.startsWith ("https://")))
        {
            setStatus ("That doesn't look like a link"); return;
        }
        url = u;
        { std::lock_guard<std::mutex> l (mtx); state.busy = true; state.key = "--"; state.camelot = ""; state.bpm = "--"; state.file = {}; }
        startThread();
    }

    //==========================================================================
    const juce::String getName() const override { return "YT Key BPM"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}   // pass-through
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == l.getMainInputChannelSet()
            && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

private:
    void setStatus (const juce::String& s) { std::lock_guard<std::mutex> l (mtx); state.status = s; }

    void run() override
    {
        auto tools  = toolsDir();
        auto ytdlp  = tools.getChildFile ("yt-dlp.exe");
        auto ffmpeg = tools.getChildFile ("ffmpeg.exe");

        auto fail = [this] (const juce::String& msg)
        {
            std::lock_guard<std::mutex> l (mtx); state.status = msg; state.busy = false;
        };

        if (! ytdlp.existsAsFile() || ! ffmpeg.existsAsFile())
            return fail ("Missing yt-dlp.exe / ffmpeg.exe in " + tools.getFullPathName());

        auto out = outputDir();
        out.createDirectory();

        setStatus ("Downloading + converting to MP3...");

        juce::StringArray args {
            ytdlp.getFullPathName(),
            "--no-playlist", "-x", "--audio-format", "mp3", "--audio-quality", "0",
            "--ffmpeg-location", tools.getFullPathName(),
            "--restrict-filenames", "--no-simulate",
            "--print", "after_move:filepath",
            "-o", out.getChildFile ("%(title).100s.%(ext)s").getFullPathName(),
            url
        };

        if (! proc.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
            return fail ("Couldn't launch yt-dlp");

        juce::MemoryOutputStream collected;
        char buf[2048];
        for (;;)
        {
            if (threadShouldExit()) { proc.kill(); return; }
            auto n = proc.readProcessOutput (buf, (int) sizeof (buf));
            if (n <= 0) break;
            collected.write (buf, (size_t) n);
        }

        auto lines = juce::StringArray::fromLines (collected.toString());
        juce::File mp3;
        for (int i = lines.size(); --i >= 0;)
        {
            juce::File f (lines[i].trim());
            if (f.existsAsFile()) { mp3 = f; break; }
        }

        if (! mp3.existsAsFile())
        {
            juce::String err = "Download failed";
            for (int i = lines.size(); --i >= 0;)
                if (lines[i].trim().isNotEmpty()) { err = lines[i].trim(); break; }
            return fail (err.substring (0, 140));
        }

        setStatus ("Analysing key + BPM...");
        auto res = analyseFile (mp3);

        std::lock_guard<std::mutex> l (mtx);
        state.busy = false;
        state.file = mp3;
        if (res.ok)
        {
            state.status  = "Done: " + mp3.getFileName();
            state.bpm     = juce::String (res.bpm, 1);
            state.key     = res.key;
            state.camelot = res.camelot;
        }
        else state.status = "Saved MP3, but analysis failed: " + res.error;
    }

    mutable std::mutex mtx;
    State state;
    juce::String url;
    juce::ChildProcess proc;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YtProcessor)
};

//==============================================================================
// Editor
//==============================================================================
class YtEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit YtEditor (YtProcessor& p) : AudioProcessorEditor (&p), proc (p)
    {
        setSize (500, 320);

        url.setTextToShowWhenEmpty ("Paste YouTube link here (right-click > Paste)", juce::Colours::grey);
        addAndMakeVisible (url);

        convert.setButtonText ("Convert to MP3");
        convert.onClick = [this] { proc.startJob (url.getText().trim()); };
        addAndMakeVisible (convert);

        openFolder.setButtonText ("Open folder");
        openFolder.onClick = [this]
        {
            auto s = proc.getState();
            if (s.file.existsAsFile()) s.file.revealToUser();
            else { YtProcessor::outputDir().createDirectory(); YtProcessor::outputDir().revealToUser(); }
        };
        addAndMakeVisible (openFolder);

        for (auto* l : { &status, &bpmLabel, &keyLabel })
        {
            l->setJustificationType (juce::Justification::centred);
            addAndMakeVisible (l);
        }
        bpmLabel.setFont (juce::FontOptions (34.0f, juce::Font::bold));
        keyLabel.setFont (juce::FontOptions (34.0f, juce::Font::bold));
        status.setFont (juce::FontOptions (14.0f));

        drag.setJustificationType (juce::Justification::centred);
        drag.setColour (juce::Label::outlineColourId, juce::Colours::grey);
        drag.setText ("Drag MP3 into FL Studio from here", juce::dontSendNotification);
        addAndMakeVisible (drag);

        startTimerHz (10);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1e1f24));
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("BPM", 20, 118, 220, 16, juce::Justification::centred);
        g.drawText ("KEY", 260, 118, 220, 16, juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (20);
        auto row = r.removeFromTop (30);
        url.setBounds (row);
        r.removeFromTop (10);
        auto btns = r.removeFromTop (32);
        convert.setBounds (btns.removeFromLeft (btns.getWidth() * 2 / 3 - 5));
        btns.removeFromLeft (10);
        openFolder.setBounds (btns);
        r.removeFromTop (10);
        status.setBounds (r.removeFromTop (24));
        r.removeFromTop (22);
        auto big = r.removeFromTop (50);
        bpmLabel.setBounds (big.removeFromLeft (220));
        keyLabel.setBounds (big.removeFromRight (220));
        r.removeFromTop (36);
        drag.setBounds (r.removeFromTop (44));
    }

private:
    struct DragLabel : public juce::Label
    {
        juce::File file;
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (file.existsAsFile() && e.getDistanceFromDragStart() > 6)
                juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
        }
    };

    void timerCallback() override
    {
        auto s = proc.getState();
        status.setText (s.status, juce::dontSendNotification);
        bpmLabel.setText (s.bpm, juce::dontSendNotification);
        keyLabel.setText (s.camelot.isNotEmpty() ? s.key + "  (" + s.camelot + ")" : s.key, juce::dontSendNotification);
        convert.setEnabled (! s.busy);
        drag.file = s.file;
        drag.setText (s.file.existsAsFile() ? "Drag: " + s.file.getFileName() : "Drag MP3 into FL Studio from here",
                      juce::dontSendNotification);
    }

    YtProcessor& proc;
    juce::TextEditor url;
    juce::TextButton convert, openFolder;
    juce::Label status, bpmLabel, keyLabel;
    DragLabel drag;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YtEditor)
};

juce::AudioProcessorEditor* YtProcessor::createEditor() { return new YtEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new YtProcessor(); }
