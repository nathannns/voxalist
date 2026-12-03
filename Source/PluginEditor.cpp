#include "PluginEditor.h"

namespace
{
    int weightForModuleType (VoxalistRack::ModuleType t) noexcept
    {
        if (t == VoxalistRack::ModuleType::empty)
            return 0;
        return (t == VoxalistRack::ModuleType::visualEq
             || t == VoxalistRack::ModuleType::dynamicEq
             || t == VoxalistRack::ModuleType::pultec
             || t == VoxalistRack::ModuleType::neve73) ? 2 : 1;
    }

    // Preset list ids: factory presets 1.., user presets from userIdBase; share actions far above.
    constexpr int userIdBase = 1001;
    constexpr int clearRackMenuItemId = 9001;
    constexpr int importMenuItemId = 10001;
    constexpr int exportMenuItemId = 10002;
    constexpr int showFolderMenuItemId = 10003;

    juce::String describePresetImportFailure (PresetManager::ImportOutcome outcome, const juce::File& file)
    {
        const auto name = "\"" + file.getFileName() + "\" ";
        switch (outcome)
        {
            case PresetManager::ImportOutcome::unreadable: return name + "could not be read. The file may be missing or corrupted.";
            case PresetManager::ImportOutcome::notAPreset: return name + "is not a Voxalist preset.";
            case PresetManager::ImportOutcome::writeFailed:
                return name + "could not be copied into your preset library. Check that you have permission to write to it.";
            case PresetManager::ImportOutcome::loadFailed: return name + "was copied into your preset library but could not be loaded.";
            case PresetManager::ImportOutcome::success:    break;
        }
        return {};
    }
}

VoxalistAudioProcessorEditor::VoxalistAudioProcessorEditor (VoxalistAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p),
      gestureCommitter (p.getEditSession()),
      mixKnob (p.getApvts(), "masterMix"),
      scGainKnob (p.getApvts(), "masterScGain", "KEY GAIN", VoxalistColours::compAmber),
      masterIoSection (p)
{
    setLookAndFeel (&lookAndFeel);
    auto& apvts = audioProcessor.getApvts();

    auto brandLogo = juce::ImageCache::getFromMemory (
        BinaryData::voxalist_logo_ivory_png, BinaryData::voxalist_logo_ivory_pngSize);
    logoButton.setLogo (brandLogo);
    logoButton.onClick = [this]
    {
        aboutPanel.setVisible (! aboutPanel.isVisible());
        if (aboutPanel.isVisible())
        {
            aboutPanel.toFront (false);
        }
    };
    addAndMakeVisible (logoButton);

    aboutPanel.setLogo (brandLogo);
    addChildComponent (aboutPanel);

    // --- Preset bar: same controls, icons and behaviour as Threadline's ---
    auto& presets = audioProcessor.getPresetManager();
    presetBox.setEditableText (true);
    presetBox.setJustificationType (juce::Justification::centred);
    presetBox.setColour (juce::ComboBox::backgroundColourId, VoxalistBar::well);
    presetBox.setColour (juce::ComboBox::textColourId, VoxalistColours::textCream);
    presetBox.setColour (juce::ComboBox::outlineColourId, VoxalistBar::well);
    presetBox.setTooltip ("Preset name: type to rename, then Save");
    presetBox.onChange = [this, &presets]
    {
        const auto id = presetBox.getSelectedId();
        if (id <= 0)
        {
            return; // typed text: a new name for the next Save
        }
        if (id < userIdBase)
        {
            presets.loadFactory (id - 1);
            afterPresetLoad();
            return;
        }
        const auto files = presets.getUserPresets();
        const auto index = id - userIdBase;
        if (juce::isPositiveAndBelow (index, files.size()) && presets.loadPreset (files.getReference (index)))
        {
            afterPresetLoad();
            return;
        }
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset Load Failed",
            "\"" + presetBox.getText() + "\" could not be read. The file may be missing or corrupted.");
        refreshPresetList();
    };
    addAndMakeVisible (presetBox);

    presetDropdownButton.setTooltip ("Preset list");
    presetDropdownButton.onClick = [this] { showPresetMenu(); };
    addAndMakeVisible (presetDropdownButton);

    prevPresetButton.setTooltip ("Previous preset");
    prevPresetButton.onClick = [this, &presets]
    {
        presets.loadPrevious();
        afterPresetLoad();
    };
    nextPresetButton.setTooltip ("Next preset");
    nextPresetButton.onClick = [this, &presets]
    {
        presets.loadNext();
        afterPresetLoad();
    };

    addPresetButton.setTooltip ("Add: save the current settings as a new preset");
    addPresetButton.onClick = [this]
    {
        presetBox.setSelectedId (0, juce::dontSendNotification);
        presetBox.setText ("NEW PRESET", juce::dontSendNotification);
        presetBox.showEditor();
    };
    savePresetButton.setTooltip ("Save: overwrite the current preset");
    savePresetButton.onClick = [this, &presets]
    {
        auto name = presetBox.getText().trim();
        if (name.isEmpty() || name == "NEW PRESET")
        {
            name = presets.generateUniqueName ("User Preset");
        }
        else if (PresetManager::isFactoryName (name))
        {
            name = presets.generateUniqueName (name); // factory presets stay read-only
        }
        if (! presets.savePreset (name))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset Save Failed",
                "\"" + name + "\" could not be written to disk. Check available disk space and permissions.");
        }
        refreshPresetList();
    };
    deletePresetButton.setTooltip ("Delete the current preset");
    deletePresetButton.onClick = [this, &presets]
    {
        presets.deleteCurrentPreset();
        afterPresetLoad();
    };
    for (auto* b : std::initializer_list<juce::Component*> { &prevPresetButton, &nextPresetButton, &addPresetButton,
                                                             &savePresetButton, &deletePresetButton })
    {
        addAndMakeVisible (*b);
    }
    refreshPresetList();

    oversamplingPills = std::make_unique<SegmentedChoicePills> (
        apvts, "masterOversampling", juce::StringArray { "1x", "2x", "4x" }, VoxalistColours::textCream, true);
    addAndMakeVisible (*oversamplingPills);

    addAndMakeVisible (masterPowerButton);
    masterPowerAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, "masterPower", masterPowerButton);
    addAndMakeVisible (masterMuteButton);
    masterMuteAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        apvts, "masterMute", masterMuteButton);

    addAndMakeVisible (mixKnob);

    undoButton.setTooltip ("Undo (Cmd+Z)");
    redoButton.setTooltip ("Redo (Cmd+Shift+Z)");
    undoButton.onClick = [this] { audioProcessor.getEditSession().undo(); afterEditRestore(); };
    redoButton.onClick = [this] { audioProcessor.getEditSession().redo(); afterEditRestore(); };
    for (auto* side : { &sideAButton, &sideBButton })
    {
        side->setHeaderStyle (true);
        side->setClickingTogglesState (false);
        side->setTooltip ("Compare: switch between two versions of the rack");
    }
    sideAButton.onClick = [this] { audioProcessor.getEditSession().selectSide (0); afterEditRestore(); };
    sideBButton.onClick = [this] { audioProcessor.getEditSession().selectSide (1); afterEditRestore(); };
    copySideButton.onClick = [this] { audioProcessor.getEditSession().copyToOtherSide(); };
    for (auto* b : std::initializer_list<juce::Component*> { &undoButton, &redoButton, &sideAButton, &sideBButton, &copySideButton })
        addAndMakeVisible (*b);
    audioProcessor.getEditSession().commit(); // baseline for the first undo step
    addMouseListener (&gestureCommitter, true);
    setWantsKeyboardFocus (true);
    scSourcePills = std::make_unique<SegmentedChoicePills> (
        apvts, "masterScSource", juce::StringArray { "INT", "EXT" }, VoxalistColours::textCream, true);
    addAndMakeVisible (*scSourcePills);
    addAndMakeVisible (scGainKnob);

    addAndMakeVisible (masterIoSection);

    // Background clicks fall through to the editor (they close an expanded EQ/Gate view).
    rackViewport.setInterceptsMouseClicks (false, true);
    rackContent.setInterceptsMouseClicks (false, true);
    rackViewport.setViewedComponent (&rackContent, false);
    rackViewport.setScrollBarsShown (false, true);
    rackViewport.setScrollBarThickness (8);
    rackViewport.getHorizontalScrollBar().setColour (juce::ScrollBar::thumbColourId, VoxalistColours::textCream.withAlpha (0.35f));
    addAndMakeVisible (rackViewport);

    for (int i = 0; i < VoxalistRack::numSlots; ++i)
    {
        auto card = std::make_unique<RackModuleCard> (
            audioProcessor,
            i,
            [this] { refreshAllRackCards (false); },
            [this] (int slotIdx) { openExpanded (slotIdx); });

        // Drag anywhere on a card (except its controls) to slide it along the rack.
        card->onDragStart = [this, i] (int screenX)
        {
            closeExpanded();
            dragOrder = filledSlots();
            draggedSlot = i;
            auto& dragged = *rackCards[(size_t) i];
            dragGrabOffset = screenX - dragged.localPointToGlobal (juce::Point<int> { 0, 0 }).x;
            dragCurrentX = dragged.getX();
            dragged.toFront (false);
            layoutRackCards(); // hides the "+" buttons
        };

        card->onDragMove = [this, i] (int screenX)
        {
            if (draggedSlot != i)
            {
                return;
            }
            auto& dragged = *rackCards[(size_t) i];
            const int localX = rackContent.getLocalPoint (nullptr, juce::Point<int> { screenX, 0 }).x - dragGrabOffset;
            dragCurrentX = juce::jlimit (rackLeadIn, juce::jmax (rackLeadIn, rackContent.getWidth() - dragged.getWidth()), localX);

            // Swap with a neighbour once the dragged card passes its midpoint.
            const auto it = std::find (dragOrder.begin(), dragOrder.end(), i);
            if (it != dragOrder.end())
            {
                if (it != dragOrder.begin() && dragCurrentX < rackCards[(size_t) *(it - 1)]->getBounds().getCentreX())
                    std::iter_swap (it, it - 1);
                else if (it + 1 != dragOrder.end()
                         && dragCurrentX + dragged.getWidth() > rackCards[(size_t) *(it + 1)]->getBounds().getCentreX())
                    std::iter_swap (it, it + 1);
            }
            layoutRackCards();
            const auto inView = rackViewport.getLocalPoint (nullptr, juce::Point<int> { screenX, 0 });
            rackViewport.autoScroll (inView.x, rackViewport.getHeight() / 2, 48, 18);
        };

        card->onDragEnd = [this, i]
        {
            if (draggedSlot != i)
            {
                return;
            }
            draggedSlot = -1;
            const auto chain = std::move (dragOrder);
            dragOrder.clear();
            if (chain != filledSlots())
                reorderRack (chain);
            else
                layoutRackCards();
        };

        card->onStepMove = [this, i] (int delta)
        {
            auto chain = filledSlots();
            const auto it = std::find (chain.begin(), chain.end(), i);
            const int dst = (int) (it - chain.begin()) + delta;
            if (it == chain.end() || dst < 0 || dst >= (int) chain.size())
            {
                return;
            }
            std::iter_swap (it, chain.begin() + dst);
            reorderRack (chain); // the chain is packed from slot 0 afterwards
            rackCards[(size_t) dst]->grabKeyboardFocus();
        };

        rackContent.addChildComponent (*card);
        rackCards[(size_t) i] = std::move (card);
    }

    for (int k = 0; k < VoxalistRack::numSlots; ++k)
    {
        auto& insert = insertButtons[(size_t) k];
        insert.onClick = [this, k]
        {
            VoxalistMenus::showCategorisedModuleMenu (insertButtons[(size_t) k], VoxalistRack::ModuleType::empty,
                [safe = juce::Component::SafePointer<VoxalistAudioProcessorEditor> (this), k] (int res)
                {
                    if (safe == nullptr)
                        return;
                    safe->insertButtons[(size_t) k].repaint(); // drop the "+" shown while the menu was open
                    if (res >= 10 && res < 30)
                    {
                        safe->audioProcessor.insertSlot (k, static_cast<VoxalistRack::ModuleType> (res - 10));
                        safe->refreshAllRackCards (false);
                    }
                });
        };
        rackContent.addChildComponent (insert);
    }

    closeExpandedEqButton.onClick = [this] { closeExpanded(); };
    addChildComponent (closeExpandedEqButton);

    setResizable (true, true);
    // Opens at its shortest: 628 px is the least height at which every module card keeps
    // full-size (>= 48 px) knobs, Comp's 8 knobs + AUTO being the tallest.
    setResizeLimits (1280, 628, 2240, 1044);
    setSize (1620, 628);

    startTimerHz (30);
}

VoxalistAudioProcessorEditor::~VoxalistAudioProcessorEditor()
{
    stopTimer();
    removeMouseListener (&gestureCommitter);
    audioProcessor.clearCurveEqSolos(); // closing the window must not leave a band soloed
    expandedCurveEq.reset();
    expandedGate.reset();
    for (auto& card : rackCards)
    {
        card.reset();
    }
    masterPowerAttach.reset();
    masterMuteAttach.reset();
    oversamplingPills.reset();
    setLookAndFeel (nullptr);
}

void VoxalistAudioProcessorEditor::refreshAllRackCards (bool forceRebuild)
{
    if (expandedSlot >= 0 && audioProcessor.getSlotType (expandedSlot) != expandedType)
    {
        closeExpanded();
    }

    for (auto& card : rackCards)
    {
        if (card != nullptr)
        {
            card->refreshFromState (forceRebuild);
        }
    }

    layoutRackCards();
    repaint();
}

void VoxalistAudioProcessorEditor::openExpanded (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return;
    }
    const auto type = audioProcessor.getSlotType (slotIndex);
    if (type != VoxalistRack::ModuleType::visualEq && type != VoxalistRack::ModuleType::noiseGate)
    {
        return;
    }

    closeExpanded();
    expandedSlot = slotIndex;
    expandedType = type;
    juce::Component* panel = nullptr;
    if (type == VoxalistRack::ModuleType::visualEq)
        panel = (expandedCurveEq = std::make_unique<VisualEQEditor> (audioProcessor, slotIndex)).get();
    else
        panel = (expandedGate = std::make_unique<GateExpandedPanel> (audioProcessor, slotIndex)).get();
    addAndMakeVisible (*panel);
    panel->toFront (false);

    closeExpandedEqButton.setVisible (true);
    closeExpandedEqButton.toFront (false);

    resized();
    repaint();
}

void VoxalistAudioProcessorEditor::closeExpanded()
{
    if (expandedCurveEq == nullptr && expandedGate == nullptr && expandedSlot < 0)
    {
        return;
    }

    expandedCurveEq.reset();
    expandedGate.reset();
    expandedSlot = -1;
    closeExpandedEqButton.setVisible (false);
    refreshAllRackCards (false);
    repaint();
}

void VoxalistAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    const juce::Component* panel = expandedCurveEq != nullptr ? static_cast<juce::Component*> (expandedCurveEq.get()) : expandedGate.get();
    if (panel != nullptr && ! panel->getBounds().contains (e.getPosition()))
    {
        closeExpanded();
    }
}

// A/B or undo replaced the tone: rebuild cards for any module-type change.
void VoxalistAudioProcessorEditor::afterEditRestore()
{
    closeExpanded();
    refreshAllRackCards (false);
}

bool VoxalistAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.getKeyCode() == 'Z' && key.getModifiers().isCommandDown())
    {
        auto& session = audioProcessor.getEditSession();
        if (key.getModifiers().isShiftDown()) session.redo(); else session.undo();
        afterEditRestore();
        return true;
    }
    return false;
}

void VoxalistAudioProcessorEditor::afterPresetLoad()
{
    closeExpanded();
    refreshAllRackCards (true);
    refreshPresetList();
}

void VoxalistAudioProcessorEditor::refreshPresetList()
{
    auto& presets = audioProcessor.getPresetManager();
    const auto current = presets.getCurrentPresetName();
    presetBox.clear (juce::dontSendNotification);
    int selectedId = 0;
    juce::String heading;
    for (const auto i : VoxalistPresets::menuOrder())
    {
        if (PresetManager::getFactoryCategory (i) != heading)
            presetBox.addSectionHeading ((heading = PresetManager::getFactoryCategory (i)).toUpperCase());
        presetBox.addItem (PresetManager::getFactoryName (i), i + 1);
        if (presets.getFactoryIndex() == i)
        {
            selectedId = i + 1;
        }
    }
    const auto files = presets.getUserPresets();
    if (! files.isEmpty())
    {
        presetBox.addSectionHeading ("USER PRESETS");
    }
    for (int i = 0; i < files.size(); ++i)
    {
        const auto name = files.getReference (i).getFileNameWithoutExtension();
        presetBox.addItem (name, userIdBase + i);
        if (presets.getFactoryIndex() < 0 && name == current)
        {
            selectedId = userIdBase + i;
        }
    }
    if (selectedId > 0)
    {
        presetBox.setSelectedId (selectedId, juce::dontSendNotification);
    }
    else
    {
        presetBox.setText (current, juce::dontSendNotification);
    }
    deletePresetButton.setEnabled (presets.isCurrentUserPreset());
    shownPresetName = current;
}

void VoxalistAudioProcessorEditor::showPresetMenu()
{
    if (VoxalistMenus::activeAnchor == &presetDropdownButton)
    {
        juce::PopupMenu::dismissAllActiveMenus();
        VoxalistMenus::activeAnchor = nullptr;
        return;
    }
    juce::PopupMenu::dismissAllActiveMenus();
    VoxalistMenus::activeAnchor = &presetDropdownButton;

    auto& presets = audioProcessor.getPresetManager();
    juce::PopupMenu menu;
    juce::String heading;
    for (const auto i : VoxalistPresets::menuOrder())
    {
        if (PresetManager::getFactoryCategory (i) != heading)
            menu.addSectionHeader ((heading = PresetManager::getFactoryCategory (i)).toUpperCase());
        menu.addItem (i + 1, PresetManager::getFactoryName (i), true, presets.getFactoryIndex() == i);
    }
    const auto files = presets.getUserPresets();
    if (! files.isEmpty())
    {
        menu.addSectionHeader ("USER PRESETS");
    }
    for (int i = 0; i < files.size(); ++i)
    {
        const auto name = files.getReference (i).getFileNameWithoutExtension();
        menu.addItem (userIdBase + i, name, true, presets.getFactoryIndex() < 0 && name == presets.getCurrentPresetName());
    }
    // Occasional actions live at the bottom of the same list, as in Threadline.
    menu.addSeparator();
    menu.addItem (importMenuItemId, "Import Preset...");
    menu.addItem (exportMenuItemId, "Export Preset...");
    menu.addItem (showFolderMenuItemId, "Show Preset Folder");
    menu.addSeparator();
    menu.addItem (clearRackMenuItemId, "Clear Entire Rack");

    menu.showMenuAsync (VoxalistMenus::anchoredOptions (presetBox, presetBox.getWidth()),
        [safe = juce::Component::SafePointer<VoxalistAudioProcessorEditor> (this), files] (int res)
        {
            if (safe != nullptr && VoxalistMenus::activeAnchor == &safe->presetDropdownButton)
            {
                VoxalistMenus::activeAnchor = nullptr;
            }
            if (safe == nullptr || res <= 0)
            {
                return;
            }
            auto& manager = safe->audioProcessor.getPresetManager();
            if (res == importMenuItemId)    { safe->importPresetFromFile(); return; }
            if (res == exportMenuItemId)    { safe->exportCurrentPreset(); return; }
            if (res == showFolderMenuItemId) { safe->showPresetFolder(); return; }
            if (res == clearRackMenuItemId)
            {
                for (int s = 0; s < VoxalistRack::numSlots; ++s)
                {
                    safe->audioProcessor.clearSlot (s);
                }
                manager.restoreIdentity ("Init", -1);
                safe->afterPresetLoad();
                return;
            }
            if (res < userIdBase)
            {
                manager.loadFactory (res - 1);
            }
            else if (! juce::isPositiveAndBelow (res - userIdBase, files.size())
                     || ! manager.loadPreset (files.getReference (res - userIdBase)))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset Load Failed",
                    "That preset could not be read. The file may be missing or corrupted.");
            }
            safe->afterPresetLoad();
        });
}

void VoxalistAudioProcessorEditor::showPresetFolder()
{
    auto folder = audioProcessor.getPresetManager().getLibraryFolder();
    if (! folder.isDirectory())
    {
        folder.createDirectory();
    }
    if (! folder.isDirectory())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset Folder Unavailable",
            "Your preset folder could not be opened:\n\n" + folder.getFullPathName());
        return;
    }
    folder.revealToUser();
}

void VoxalistAudioProcessorEditor::exportCurrentPreset()
{
    presetFileChooser = std::make_unique<juce::FileChooser> (
        "Export Voxalist Preset",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile (audioProcessor.getPresetManager().getSuggestedExportFileName()),
        PresetManager::getShareFileWildcard());

    presetFileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                    | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = juce::Component::SafePointer<VoxalistAudioProcessorEditor> (this)] (const juce::FileChooser& chooser)
        {
            if (safe == nullptr)
            {
                return;
            }
            auto file = chooser.getResult();
            if (file == juce::File {})
            {
                return;
            }
            // A typed name without an extension would not show up in the import filter.
            if (! PresetManager::isImportableFile (file))
            {
                file = file.withFileExtension (PresetManager::shareFileExtension);
            }
            if (! safe->audioProcessor.getPresetManager().exportPresetTo (file))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset Export Failed",
                    "\"" + file.getFileName() + "\" could not be written. Check that you have permission to save to that folder.");
            }
        });
}

void VoxalistAudioProcessorEditor::importPresetFromFile()
{
    presetFileChooser = std::make_unique<juce::FileChooser> (
        "Import Voxalist Preset", juce::File {}, PresetManager::getShareFileWildcard());

    presetFileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<VoxalistAudioProcessorEditor> (this)] (const juce::FileChooser& chooser)
        {
            if (safe == nullptr)
            {
                return;
            }
            const auto file = chooser.getResult();
            if (file == juce::File {})
            {
                return;
            }
            juce::String importedName;
            const auto outcome = safe->audioProcessor.getPresetManager().importPresetFrom (file, importedName);
            safe->afterPresetLoad();
            if (outcome != PresetManager::ImportOutcome::success)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Preset Import Failed",
                                                        describePresetImportFailure (outcome, file));
            }
        });
}

void VoxalistAudioProcessorEditor::timerCallback()
{
    masterIoSection.tickMeters();
    {
        const auto& session = audioProcessor.getEditSession();
        undoButton.setEnabled (session.canUndo());
        redoButton.setEnabled (session.canRedo());
        const int side = session.getActiveSide();
        sideAButton.setToggleState (side == 0, juce::dontSendNotification);
        sideBButton.setToggleState (side == 1, juce::dontSendNotification);
        const auto copyTip = side == 0 ? "Copy A to B" : "Copy B to A";
        if (copySideButton.getTooltip() != copyTip) { copySideButton.setTooltip (copyTip); copySideButton.setTitle (copyTip); }
    }
    repaint (scMeterBounds.getUnion (scStatusBounds));

    // The host can switch programs (or restore a session) behind the editor's back.
    if (audioProcessor.getPresetManager().getCurrentPresetName() != shownPresetName)
    {
        afterPresetLoad();
    }

    bool weightsChanged = false;
    for (int i = 0; i < VoxalistRack::numSlots; ++i)
    {
        const int w = weightForModuleType (audioProcessor.getSlotType (i));
        if (w != cachedSlotWeights[(size_t) i])
        {
            weightsChanged = true;
        }
        if (rackCards[(size_t) i] != nullptr)
        {
            rackCards[(size_t) i]->tickCard();
        }
    }

    if (weightsChanged && draggedSlot < 0)
    {
        layoutRackCards();
    }

    if (expandedSlot >= 0 && audioProcessor.getSlotType (expandedSlot) != expandedType)
    {
        closeExpanded();
    }
    else if (expandedCurveEq != nullptr)
    {
        expandedCurveEq->tickSpectrum();
    }
    else if (expandedGate != nullptr)
    {
        expandedGate->tick();
    }
}

void VoxalistAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (VoxalistColours::background);

    // Signature Voxalist Cobalt (#0f3473) top studio bar, holding Threadline's flat preset card.
    g.setColour (VoxalistColours::headerBar);
    g.fillRect (0, 0, getWidth(), headerHeight);
    g.setColour (VoxalistColours::textCream.withAlpha (0.16f));
    g.drawHorizontalLine (headerHeight - 1, 0.0f, (float) getWidth());

    g.setColour (VoxalistBar::card);
    g.fillRect (presetCardBounds);
    g.setColour (VoxalistBar::divider);
    for (auto x : presetCardDividerXs)
    {
        g.fillRect (x, presetCardBounds.getY(), 1, presetCardBounds.getHeight());
    }

    // Bottom bar: the header's cobalt band, mirrored, holding a flat settings card.
    const auto band = getLocalBounds().removeFromBottom (bottomBarHeight);
    g.setColour (VoxalistColours::headerBar);
    g.fillRect (band);
    g.setColour (VoxalistColours::textCream.withAlpha (0.16f));
    g.drawHorizontalLine (band.getY(), 0.0f, (float) getWidth());
    g.setColour (VoxalistBar::card);
    g.fillRect (bottomCardBounds);
    g.setColour (VoxalistBar::divider);
    for (auto x : bottomCardDividerXs)
    {
        g.fillRect (x, bottomCardBounds.getY(), 1, bottomCardBounds.getHeight());
    }
    g.setColour (VoxalistColours::textCream);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("SIDECHAIN", sidechainLabelBounds, juce::Justification::centredLeft, false);
    g.drawText ("OVERSAMPLING", oversamplingLabelBounds, juce::Justification::centredLeft, false);
    paintSidechainStatus (g);
}

void VoxalistAudioProcessorEditor::paintSidechainStatus (juce::Graphics& g)
{
    const auto& engine = audioProcessor.getRackEngine();
    const auto* src = audioProcessor.getApvts().getRawParameterValue ("masterScSource");
    const bool ext = src != nullptr && src->load() >= 0.5f;
    const bool connected = engine.isKeyConnected();

    g.setColour (VoxalistColours::textMuted);
    g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
    g.drawText ("KEY", scMeterBounds.withWidth (30), juce::Justification::centredLeft, false);

    // Key peak meter, -60..0 dBFS.
    const auto track = scMeterBounds.withTrimmedLeft (30).toFloat().withSizeKeepingCentre ((float) scMeterBounds.getWidth() - 30.0f, 8.0f);
    g.setColour (VoxalistBar::well);
    g.fillRect (track);
    const auto db = juce::Decibels::gainToDecibels (engine.getKeyPeak(), -60.0f);
    g.setColour (ext && connected ? VoxalistColours::compAmber : VoxalistColours::textMuted.withAlpha (0.35f));
    g.fillRect (track.withWidth (track.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f)));

    const auto text = ! ext       ? juce::String ("INT: each Gate and compressor listens to its own input")
                    : ! connected ? juce::String ("EXT: no sidechain input. Route a key to Voxalist's sidechain in your DAW")
                                  : juce::String ("EXT: the key drives every Gate and compressor");
    g.setColour (ext && ! connected ? VoxalistColours::compAmber : VoxalistColours::textMuted);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText (text, scStatusBounds, juce::Justification::centredLeft, true);
}

juce::Rectangle<int> VoxalistAudioProcessorEditor::getMasterIoArea() const noexcept
{
    const auto mainArea = getLocalBounds().withTrimmedTop (headerHeight).withTrimmedBottom (bottomBarHeight).reduced (12, 8);
    constexpr int ioWidth = 140; // two stereo meters + scale; 64 px columns keep the knobs at 50 px
    return { mainArea.getRight() - ioWidth, mainArea.getY(), ioWidth, mainArea.getHeight() };
}

juce::Rectangle<int> VoxalistAudioProcessorEditor::getRackArea() const noexcept
{
    const auto mainArea = getLocalBounds().withTrimmedTop (headerHeight).withTrimmedBottom (bottomBarHeight).reduced (12, 8);
    const auto ioArea = getMasterIoArea();
    return mainArea.withRight (ioArea.getX() - 8);
}

std::vector<int> VoxalistAudioProcessorEditor::filledSlots() const
{
    std::vector<int> chain;
    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        if (audioProcessor.getSlotType (s) != VoxalistRack::ModuleType::empty)
            chain.push_back (s);
    return chain;
}

void VoxalistAudioProcessorEditor::reorderRack (const std::vector<int>& chain)
{
    VoxalistAudioProcessor::SlotOrder order {};
    size_t n = 0;
    for (auto s : chain)
        order[n++] = s;
    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        if (std::find (chain.begin(), chain.end(), s) == chain.end())
            order[n++] = s;
    audioProcessor.applySlotOrder (order);
    refreshAllRackCards (false);
}

void VoxalistAudioProcessorEditor::layoutRackCards()
{
    const int height = getRackArea().getHeight();
    const int viewW = rackViewport.getWidth();
    // Nine 1x cards fill the view; a longer chain scrolls.
    const int unit = juce::jmax (80, (viewW - rackLeadIn - 8 * rackSeam) / 9);
    const auto chain = draggedSlot >= 0 ? dragOrder : filledSlots();
    const bool hasRoom = (int) chain.size() < VoxalistRack::numSlots;

    std::array<bool, VoxalistRack::numSlots> shown {};
    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        cachedSlotWeights[(size_t) s] = weightForModuleType (audioProcessor.getSlotType (s));

    int x = rackLeadIn;
    for (size_t k = 0; k < chain.size(); ++k)
    {
        const int slot = chain[k];
        const int w = unit * juce::jmax (1, cachedSlotWeights[(size_t) slot]);
        rackCards[(size_t) slot]->setBounds (slot == draggedSlot ? dragCurrentX : x, 0, w, height);
        shown[(size_t) slot] = true;
        insertButtons[k].setBounds (juce::Rectangle<int> (22, 96).withCentre ({ juce::jmax (11, x - rackSeam / 2), height / 2 }));
        x += w + rackSeam;
    }
    for (size_t k = 0; k < insertButtons.size(); ++k)
        insertButtons[k].setVisible (hasRoom && draggedSlot < 0 && k < chain.size());

    // The add card (any free slot: adding appends to the chain) fills the rest of the view.
    int right = x - rackSeam;
    for (int s = 0; hasRoom && s < VoxalistRack::numSlots; ++s)
    {
        if (audioProcessor.getSlotType (s) == VoxalistRack::ModuleType::empty)
        {
            const int w = juce::jmax (unit, viewW - x);
            rackCards[(size_t) s]->setBounds (x, 0, w, height);
            shown[(size_t) s] = true;
            right = x + w;
            break;
        }
    }
    for (int s = 0; s < VoxalistRack::numSlots; ++s)
        rackCards[(size_t) s]->setVisible (shown[(size_t) s]);
    rackContent.setSize (juce::jmax (viewW, right), height);
}

void VoxalistAudioProcessorEditor::resized()
{
    aboutPanel.setBounds (getLocalBounds());

    auto header = getLocalBounds().removeFromTop (headerHeight);
    const auto logoArea = header.removeFromLeft (176);
    logoButton.setBounds (logoArea.withSizeKeepingCentre (126, 42).withX (18));

    // Threadline's preset card geometry, slimmed: 46 tall, 13/6 padding, 38 prev/next, 36 list,
    // 40 Add/Save/Delete, 44 power, 26 between cells with a hairline in each gap.
    constexpr int presetCardHeight = 46;
    mixKnob.setBounds (header.removeFromLeft (64).withSizeKeepingCentre (64, presetCardHeight + 8));
    header.removeFromLeft (12);
    // Name box capped at 400 px (the Mix knob took its room); the card centres on the window
    // but never slides under the Mix knob. 700 px = the card's fixed controls and gaps below.
    constexpr int presetNameWidth = 400, presetCardFixedWidth = 700;
    const int presetCardWidth = juce::jmin (presetCardFixedWidth + presetNameWidth, header.getWidth() - 31);
    const int presetCardX = juce::jmax (header.getX(), getWidth() / 2 - presetCardWidth / 2);
    presetCardBounds = { presetCardX, header.getY() + (headerHeight - presetCardHeight) / 2, presetCardWidth, presetCardHeight };
    auto presetArea = presetCardBounds.reduced (13, 6);
    constexpr int navControlSize = 38, dropdownControlSize = 36, actionControlSize = 40, powerControlSize = 44;
    constexpr int topBarGap = 6, cellGap = 26;
    const auto dividerIn = [] (juce::Rectangle<int> gap) { return gap.getX() + gap.getWidth() / 2; };

    prevPresetButton.setBounds (presetArea.removeFromLeft (navControlSize));
    presetArea.removeFromLeft (topBarGap);
    nextPresetButton.setBounds (presetArea.removeFromLeft (navControlSize));
    presetCardDividerXs[0] = dividerIn (presetArea.removeFromLeft (cellGap));

    masterPowerButton.setBounds (presetArea.removeFromRight (powerControlSize).expanded (0, 2));
    presetArea.removeFromRight (topBarGap);
    masterMuteButton.setBounds (presetArea.removeFromRight (powerControlSize).expanded (0, 2));
    presetCardDividerXs[4] = dividerIn (presetArea.removeFromRight (cellGap));
    copySideButton.setBounds (presetArea.removeFromRight (actionControlSize));
    presetArea.removeFromRight (4);
    sideBButton.setBounds (presetArea.removeFromRight (30).withSizeKeepingCentre (30, 24));
    presetArea.removeFromRight (4);
    sideAButton.setBounds (presetArea.removeFromRight (30).withSizeKeepingCentre (30, 24));
    presetCardDividerXs[3] = dividerIn (presetArea.removeFromRight (cellGap));
    redoButton.setBounds (presetArea.removeFromRight (actionControlSize));
    presetArea.removeFromRight (topBarGap);
    undoButton.setBounds (presetArea.removeFromRight (actionControlSize));
    presetCardDividerXs[2] = dividerIn (presetArea.removeFromRight (cellGap));

    deletePresetButton.setBounds (presetArea.removeFromRight (actionControlSize));
    presetArea.removeFromRight (topBarGap);
    savePresetButton.setBounds (presetArea.removeFromRight (actionControlSize));
    presetArea.removeFromRight (topBarGap);
    addPresetButton.setBounds (presetArea.removeFromRight (actionControlSize));
    presetCardDividerXs[1] = dividerIn (presetArea.removeFromRight (cellGap));
    presetDropdownButton.setBounds (presetArea.removeFromRight (dropdownControlSize));
    presetDropdownButton.toFront (false);
    presetArea.removeFromRight (topBarGap);
    presetBox.setBounds (presetArea);

    // Bottom settings bar: OVERSAMPLING 1x/2x/4x | SIDECHAIN INT/EXT | KEY GAIN | key meter + status.
    bottomCardBounds = getLocalBounds().removeFromBottom (bottomBarHeight).reduced (12, 0)
                           .withSizeKeepingCentre (getWidth() - 24, 36);
    {
        auto cells = bottomCardBounds.reduced (14, 0);
        auto os = cells.removeFromLeft (220);
        bottomCardDividerXs[0] = cells.getX() + 13;
        cells.removeFromLeft (26);
        auto source = cells.removeFromLeft (190);
        bottomCardDividerXs[1] = cells.getX() + 13;
        cells.removeFromLeft (26);
        auto gain = cells.removeFromLeft (150);
        bottomCardDividerXs[2] = cells.getX() + 13;
        cells.removeFromLeft (26);
        scMeterBounds = cells.removeFromLeft (220).withSizeKeepingCentre (220, 20);
        bottomCardDividerXs[3] = cells.getX() + 13;
        cells.removeFromLeft (26);
        scStatusBounds = cells;
        oversamplingLabelBounds = os.removeFromLeft (112);
        oversamplingPills->setBounds (os.withSizeKeepingCentre (os.getWidth(), 24));
        sidechainLabelBounds = source.removeFromLeft (84);
        scSourcePills->setBounds (source.withSizeKeepingCentre (source.getWidth(), 24));
        scGainKnob.setBounds (gain.withSizeKeepingCentre (gain.getWidth(), 32));
    }

    masterIoSection.setBounds (getMasterIoArea());
    // The view reaches into the left margin (room for the first "+") and the bottom margin
    // (the scroll bar), so the cards keep the rack area.
    rackViewport.setBounds (getRackArea().withTrimmedLeft (-rackLeadIn).withTrimmedBottom (-8));
    layoutRackCards();

    if (auto* panel = expandedCurveEq != nullptr ? static_cast<juce::Component*> (expandedCurveEq.get()) : expandedGate.get())
    {
        const auto rackArea = getRackArea();
        auto modalArea = rackArea.reduced (28, 16);
        panel->setBounds (modalArea);
        closeExpandedEqButton.setBounds (modalArea.getRight() - 72, modalArea.getY() + 10, 60, 24);
    }
}
