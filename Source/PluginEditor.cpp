#include "PluginEditor.h"

namespace
{
    int weightForModuleType (VoxalistRack::ModuleType t) noexcept
    {
        return (t == VoxalistRack::ModuleType::visualEq
             || t == VoxalistRack::ModuleType::graphicEq) ? 2 : 1;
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
    : AudioProcessorEditor (&p), audioProcessor (p), masterIoSection (p)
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

    addAndMakeVisible (masterIoSection);

    for (int i = 0; i < VoxalistRack::numSlots; ++i)
    {
        auto card = std::make_unique<RackModuleCard> (
            audioProcessor,
            i,
            [this] { refreshAllRackCards (false); },
            [this] (int slotIdx) { openExpandedCurveEq (slotIdx); });

        // Rockalizer-style live horizontal card-sliding drag handle!
        card->gripHandle.onStart = [this, i] (int screenX)
        {
            closeExpandedCurveEq();
            draggedSlot = i;
            visualOrder = { 0, 1, 2, 3, 4, 5, 6, 7 };
            const auto cardGlobalX = rackCards[(size_t) i]->localPointToGlobal (juce::Point<int> { 0, 0 }).x;
            dragGrabOffset = screenX - cardGlobalX;
            dragCurrentX = rackCards[(size_t) i]->getX();
            rackCards[(size_t) i]->toFront (false);
        };

        card->gripHandle.onDrag = [this, i] (int screenX)
        {
            if (draggedSlot != i)
            {
                return;
            }
            const auto rackArea = getRackArea();
            const int cardW = rackCards[(size_t) i]->getWidth();
            const int localX = getLocalPoint (nullptr, juce::Point<int> { screenX, 0 }).x - dragGrabOffset;
            dragCurrentX = juce::jlimit (rackArea.getX(), rackArea.getRight() - cardW, localX);

            // Check neighbor midpoint crossings with natural geometric hysteresis for 1x & 2x cards.
            int totalW = 0;
            for (int pos = 0; pos < VoxalistRack::numSlots; ++pos)
            {
                totalW += weightForModuleType (audioProcessor.getSlotType (visualOrder[(size_t) pos]));
            }
            const int gap = 6;
            const int usableW = juce::jmax (200, rackArea.getWidth() - gap * (VoxalistRack::numSlots - 1));

            std::array<int, VoxalistRack::numSlots> x0s {}, x1s {};
            int cum = 0, curPos = -1;
            for (int pos = 0; pos < VoxalistRack::numSlots; ++pos)
            {
                const int orig = visualOrder[(size_t) pos];
                if (orig == draggedSlot) curPos = pos;
                x0s[(size_t) pos] = rackArea.getX() + juce::roundToInt ((double) usableW * cum / totalW) + pos * gap;
                cum += weightForModuleType (audioProcessor.getSlotType (orig));
                x1s[(size_t) pos] = rackArea.getX() + juce::roundToInt ((double) usableW * cum / totalW) + pos * gap;
            }

            if (curPos > 0)
            {
                const int leftMid = (x0s[(size_t) (curPos - 1)] + x1s[(size_t) (curPos - 1)]) / 2;
                if (dragCurrentX < leftMid)
                {
                    std::swap (visualOrder[(size_t) curPos], visualOrder[(size_t) (curPos - 1)]);
                }
            }
            if (curPos >= 0 && curPos + 1 < VoxalistRack::numSlots)
            {
                const int rightMid = (x0s[(size_t) (curPos + 1)] + x1s[(size_t) (curPos + 1)]) / 2;
                if (dragCurrentX + cardW > rightMid)
                {
                    std::swap (visualOrder[(size_t) curPos], visualOrder[(size_t) (curPos + 1)]);
                }
            }

            layoutRackCards();
        };

        card->gripHandle.onFinish = [this, i]
        {
            if (draggedSlot != i)
            {
                return;
            }
            int targetPos = i;
            for (int pos = 0; pos < VoxalistRack::numSlots; ++pos)
            {
                if (visualOrder[(size_t) pos] == i)
                {
                    targetPos = pos;
                    break;
                }
            }
            draggedSlot = -1;
            visualOrder = { 0, 1, 2, 3, 4, 5, 6, 7 };

            if (targetPos != i)
            {
                audioProcessor.moveSlotInRack (i, targetPos);
                refreshAllRackCards (false);
            }
            else
            {
                layoutRackCards();
            }
        };

        card->gripHandle.onStepMove = [this, i] (int delta)
        {
            const int dst = juce::jlimit (0, VoxalistRack::numSlots - 1, i + delta);
            if (dst != i)
            {
                audioProcessor.moveSlotInRack (i, dst);
                refreshAllRackCards (false);
                if (rackCards[(size_t) dst] != nullptr)
                {
                    rackCards[(size_t) dst]->gripHandle.grabKeyboardFocus();
                }
            }
        };

        addAndMakeVisible (*card);
        rackCards[(size_t) i] = std::move (card);
    }

    closeExpandedEqButton.onClick = [this] { closeExpandedCurveEq(); };
    addChildComponent (closeExpandedEqButton);

    setResizable (true, true);
    setResizeLimits (1280, 594, 2240, 980);
    setSize (1620, 694);

    startTimerHz (30);
}

VoxalistAudioProcessorEditor::~VoxalistAudioProcessorEditor()
{
    stopTimer();
    expandedCurveEq.reset();
    for (auto& card : rackCards)
    {
        card.reset();
    }
    masterPowerAttach.reset();
    oversamplingPills.reset();
    setLookAndFeel (nullptr);
}

void VoxalistAudioProcessorEditor::refreshAllRackCards (bool forceRebuild)
{
    if (expandedEqSlot >= 0
        && audioProcessor.getSlotType (expandedEqSlot) != VoxalistRack::ModuleType::visualEq)
    {
        closeExpandedCurveEq();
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

void VoxalistAudioProcessorEditor::openExpandedCurveEq (int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= VoxalistRack::numSlots)
    {
        return;
    }
    if (audioProcessor.getSlotType (slotIndex) != VoxalistRack::ModuleType::visualEq)
    {
        return;
    }

    expandedEqSlot = slotIndex;
    expandedCurveEq = std::make_unique<VisualEQEditor> (audioProcessor, slotIndex);
    addAndMakeVisible (*expandedCurveEq);
    expandedCurveEq->toFront (false);

    closeExpandedEqButton.setVisible (true);
    closeExpandedEqButton.toFront (false);

    resized();
    repaint();
}

void VoxalistAudioProcessorEditor::closeExpandedCurveEq()
{
    if (expandedCurveEq == nullptr && expandedEqSlot < 0)
    {
        return;
    }

    expandedCurveEq.reset();
    expandedEqSlot = -1;
    closeExpandedEqButton.setVisible (false);
    refreshAllRackCards (false);
    repaint();
}

void VoxalistAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    if (expandedCurveEq != nullptr && ! expandedCurveEq->getBounds().contains (e.getPosition()))
    {
        closeExpandedCurveEq();
    }
}

void VoxalistAudioProcessorEditor::afterPresetLoad()
{
    closeExpandedCurveEq();
    refreshAllRackCards (true);
    refreshPresetList();
}

void VoxalistAudioProcessorEditor::refreshPresetList()
{
    auto& presets = audioProcessor.getPresetManager();
    const auto current = presets.getCurrentPresetName();
    presetBox.clear (juce::dontSendNotification);
    presetBox.addSectionHeading ("FACTORY");
    int selectedId = 0;
    for (int i = 0; i < PresetManager::getNumFactoryPresets(); ++i)
    {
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
    menu.addSectionHeader ("FACTORY");
    for (int i = 0; i < PresetManager::getNumFactoryPresets(); ++i)
    {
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

    if (expandedCurveEq != nullptr)
    {
        if (expandedEqSlot < 0
            || audioProcessor.getSlotType (expandedEqSlot) != VoxalistRack::ModuleType::visualEq)
        {
            closeExpandedCurveEq();
        }
        else
        {
            expandedCurveEq->tickSpectrum();
        }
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
}

juce::Rectangle<int> VoxalistAudioProcessorEditor::getMasterIoArea() const noexcept
{
    const auto mainArea = getLocalBounds().withTrimmedTop (headerHeight).reduced (12, 10);
    const int ioWidth = juce::jlimit (154, 186, juce::roundToInt ((float) getWidth() * 0.102f));
    return { mainArea.getRight() - ioWidth, mainArea.getY(), ioWidth, mainArea.getHeight() };
}

juce::Rectangle<int> VoxalistAudioProcessorEditor::getRackArea() const noexcept
{
    const auto mainArea = getLocalBounds().withTrimmedTop (headerHeight).reduced (12, 10);
    const auto ioArea = getMasterIoArea();
    return mainArea.withRight (ioArea.getX() - 8);
}

void VoxalistAudioProcessorEditor::layoutRackCards()
{
    const auto rackArea = getRackArea();
    const auto& order = (draggedSlot >= 0) ? visualOrder : std::array<int, VoxalistRack::numSlots> { 0, 1, 2, 3, 4, 5, 6, 7 };

    int totalWeight = 0;
    for (int i = 0; i < VoxalistRack::numSlots; ++i)
    {
        cachedSlotWeights[(size_t) i] = weightForModuleType (audioProcessor.getSlotType (i));
        totalWeight += cachedSlotWeights[(size_t) i];
    }

    const int gap = 6;
    const int usableW = juce::jmax (200, rackArea.getWidth() - gap * (VoxalistRack::numSlots - 1));
    int cumWeight = 0;

    for (int pos = 0; pos < VoxalistRack::numSlots; ++pos)
    {
        const int origIdx = order[(size_t) pos];
        const int wUnits = cachedSlotWeights[(size_t) origIdx];
        const int x0 = rackArea.getX()
                     + juce::roundToInt ((double) usableW * (double) cumWeight / (double) totalWeight)
                     + pos * gap;
        cumWeight += wUnits;
        const int x1 = rackArea.getX()
                     + juce::roundToInt ((double) usableW * (double) cumWeight / (double) totalWeight)
                     + pos * gap;
        const int w = x1 - x0;

        if (rackCards[(size_t) origIdx] != nullptr)
        {
            if (origIdx == draggedSlot)
            {
                rackCards[(size_t) origIdx]->setBounds (dragCurrentX, rackArea.getY(), w, rackArea.getHeight());
            }
            else
            {
                rackCards[(size_t) origIdx]->setBounds (x0, rackArea.getY(), w, rackArea.getHeight());
            }
        }
    }
}

void VoxalistAudioProcessorEditor::resized()
{
    aboutPanel.setBounds (getLocalBounds());

    auto header = getLocalBounds().removeFromTop (headerHeight);
    const auto logoArea = header.removeFromLeft (176);
    logoButton.setBounds (logoArea.withSizeKeepingCentre (126, 46).withX (18));

    // Threadline's preset card geometry: 56 tall, 13/10 padding, 38 prev/next, 36 list,
    // 40 Add/Save/Delete, 44 power, 26 between cells with a hairline in each gap.
    constexpr int presetCardHeight = 56;
    presetCardBounds = header.withSizeKeepingCentre (header.getWidth() - 62, presetCardHeight)
                             .withY (header.getY() + (headerHeight - presetCardHeight) / 2);
    auto presetArea = presetCardBounds.reduced (13, 10);
    constexpr int navControlSize = 38, dropdownControlSize = 36, actionControlSize = 40, powerControlSize = 44;
    constexpr int topBarGap = 6, cellGap = 26;
    const auto dividerIn = [] (juce::Rectangle<int> gap) { return gap.getX() + gap.getWidth() / 2; };

    prevPresetButton.setBounds (presetArea.removeFromLeft (navControlSize));
    presetArea.removeFromLeft (topBarGap);
    nextPresetButton.setBounds (presetArea.removeFromLeft (navControlSize));
    presetCardDividerXs[0] = dividerIn (presetArea.removeFromLeft (cellGap));

    masterPowerButton.setBounds (presetArea.removeFromRight (powerControlSize).expanded (0, 4));
    presetCardDividerXs[3] = dividerIn (presetArea.removeFromRight (cellGap));
    oversamplingPills->setBounds (presetArea.removeFromRight (98).withSizeKeepingCentre (98, 26));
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

    masterIoSection.setBounds (getMasterIoArea());
    layoutRackCards();

    if (expandedCurveEq != nullptr)
    {
        const auto rackArea = getRackArea();
        auto modalArea = rackArea.reduced (28, 16);
        expandedCurveEq->setBounds (modalArea);
        closeExpandedEqButton.setBounds (modalArea.getRight() - 72, modalArea.getY() + 10, 60, 24);
    }
}
