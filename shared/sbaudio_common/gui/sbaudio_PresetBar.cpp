namespace sbaudio
{
using namespace juce;

//==============================================================================
PresetSaveOverlay::PresetSaveOverlay()
{
    name.setFont (uiFont (14.0f));
    name.setJustification (Justification::centredLeft);
    name.onReturnKey = [this] { saveBtn.triggerClick(); };
    name.onEscapeKey = [this] { setVisible (false); };
    name.onTextChange = [this] { updateHint(); };
    addAndMakeVisible (name);

    saveBtn.setColour (TextButton::buttonOnColourId, colours::accent);
    saveBtn.setToggleState (true, dontSendNotification);
    saveBtn.onClick = [this]
    {
        const auto n = name.getText().trim();
        if (n.isEmpty())
            return;
        setVisible (false);
        if (onSave) onSave (n);
    };
    cancelBtn.onClick = [this] { setVisible (false); };
    addAndMakeVisible (saveBtn);
    addAndMakeVisible (cancelBtn);

    hint.setFont (uiFont (11.0f));
    hint.setColour (Label::textColourId, colours::amber);
    addAndMakeVisible (hint);
}

void PresetSaveOverlay::show (const String& initialName)
{
    name.setText (initialName, dontSendNotification);
    updateHint();
    setVisible (true);
    toFront (true);
    name.grabKeyboardFocus();
    name.selectAll();
}

void PresetSaveOverlay::updateHint()
{
    const auto n = name.getText().trim();
    const bool ex = n.isNotEmpty() && exists && exists (n);
    hint.setText (ex ? String (CharPointer_UTF8 ("Finnes allerede – lagring overskriver den.")) : String(), dontSendNotification);
    saveBtn.setButtonText (ex ? "OVERSKRIV" : "LAGRE");
}

Rectangle<int> PresetSaveOverlay::box() const { return getLocalBounds().withSizeKeepingCentre (380, 150); }

void PresetSaveOverlay::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.55f));
    auto b = box().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (b, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (b, 8.0f, 1.0f);
    g.setColour (colours::text);
    g.setFont (uiFont (14.0f, true));
    g.drawText ("Lagre preset", b.reduced (18.0f, 12.0f).removeFromTop (20.0f), Justification::centredLeft);
}

void PresetSaveOverlay::resized()
{
    auto b = box().reduced (18, 12);
    b.removeFromTop (26);
    name.setBounds (b.removeFromTop (30));
    hint.setBounds (b.removeFromTop (22));
    auto row = b.removeFromBottom (30);
    saveBtn.setBounds (row.removeFromRight (100));
    row.removeFromRight (8);
    cancelBtn.setBounds (row.removeFromRight (90));
}

//==============================================================================
PresetSearchOverlay::PresetSearchOverlay (PresetManager& pm) : presets (pm)
{
    query.setFont (uiFont (14.0f));
    query.setJustification (Justification::centredLeft);
    query.setTextToShowWhenEmpty (CharPointer_UTF8 ("Søk etter navn eller kategori …"), colours::textDim);
    query.onTextChange = [this] { updateHits(); };
    query.onReturnKey = [this] { loadRow (jmax (0, list.getSelectedRow()), true); };
    query.onEscapeKey = [this] { setVisible (false); };
    query.onKey = [this] (const KeyPress& k)
    {
        const int n = (int) hits.size();
        if (n == 0) return false;
        int step = 0;
        if (k == KeyPress::upKey) step = -1;
        else if (k == KeyPress::downKey) step = 1;
        else if (k == KeyPress::pageUpKey) step = -8;
        else if (k == KeyPress::pageDownKey) step = 8;
        else return false;
        const int row = jlimit (0, n - 1, list.getSelectedRow() + step);
        list.selectRow (row);
        return true;
    };
    addAndMakeVisible (query);

    list.setModel (this);
    list.setRowHeight (24);
    list.setColour (ListBox::backgroundColourId, colours::well);
    list.setColour (ListBox::outlineColourId, colours::panelEdge);
    list.setOutlineThickness (1);
    list.setWantsKeyboardFocus (false);
    addAndMakeVisible (list);

    countLabel.setFont (uiFont (11.0f));
    countLabel.setColour (Label::textColourId, colours::textDim);
    addAndMakeVisible (countLabel);

    closeBtn.onClick = [this] { setVisible (false); };
    addAndMakeVisible (closeBtn);
}

void PresetSearchOverlay::show()
{
    if (auto* p = getParentComponent())
        setBounds (p->getLocalBounds());
    all = presets.getAllPresets();
    query.setText ({}, dontSendNotification);
    updateHits();

    // start on the current preset so arrow keys continue from there
    const auto cur = presets.getCurrentPresetName();
    const bool curFactory = presets.isCurrentFactory();
    for (int i = 0; i < (int) hits.size(); ++i)
        if (hits[(size_t) i].name == cur && hits[(size_t) i].factory == curFactory)
        {
            list.selectRow (i);
            break;
        }

    setVisible (true);
    toFront (true);
    query.grabKeyboardFocus();
}

void PresetSearchOverlay::updateHits()
{
    // every word must appear somewhere in "name + kind"; dashes count as spaces
    const String dash (CharPointer_UTF8 ("–"));
    auto words = StringArray::fromTokens (query.getText().replace (dash, " ").toLowerCase(), " ", "");
    words.removeEmptyStrings();

    hits.clear();
    for (const auto& e : all)
    {
        const auto hay = (e.name.replace (dash, " ") + (e.factory ? " fabrikk" : String (CharPointer_UTF8 (" mine egne")))).toLowerCase();
        bool ok = true;
        for (const auto& w : words)
            ok = ok && hay.contains (w);
        if (ok)
            hits.push_back (e);
    }
    list.updateContent();
    list.deselectAllRows();
    if (! hits.empty())
        list.selectRow (0);
    list.repaint();

    const int n = (int) hits.size();
    countLabel.setText (n == 0 ? String ("Ingen treff")
                               : String (n) + " av " + String ((int) all.size())
                                     + String (CharPointer_UTF8 ("  ·  klikk = prøv, dobbeltklikk / Enter = velg og lukk")),
                        dontSendNotification);
}

void PresetSearchOverlay::loadRow (int row, bool close)
{
    if (! isPositiveAndBelow (row, (int) hits.size()))
        return;
    presets.load (hits[(size_t) row]);
    list.selectRow (row);
    if (onPresetLoaded) onPresetLoaded();
    if (close)
        setVisible (false);
    else
        query.grabKeyboardFocus();
}

void PresetSearchOverlay::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (! isPositiveAndBelow (row, (int) hits.size()))
        return;
    const auto& e = hits[(size_t) row];
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.25f));
        g.fillRect (0, 0, w, h);
    }

    const String dash (CharPointer_UTF8 (" – "));
    String cat, name = e.name;
    if (e.name.contains (dash))
    {
        cat = e.name.upToFirstOccurrenceOf (dash, false, false);
        name = e.name.fromFirstOccurrenceOf (dash, false, false);
    }
    if (! e.factory)
        cat = "Egen";

    auto r = Rectangle<int> (0, 0, w, h).reduced (10, 0);
    if (cat.isNotEmpty())
    {
        g.setColour (e.factory ? colours::textDim : colours::amber);
        g.setFont (uiFont (11.0f));
        g.drawText (cat, r.removeFromLeft (90), Justification::centredLeft, true);
    }
    const bool current = e.name == presets.getCurrentPresetName() && e.factory == presets.isCurrentFactory();
    g.setColour (current ? colours::accent : colours::text);
    g.setFont (uiFont (13.0f, current));
    g.drawText (name, r, Justification::centredLeft, true);
}

Rectangle<int> PresetSearchOverlay::box() const
{
    return getLocalBounds().withSizeKeepingCentre (jmin (460, getWidth() - 40), jmin (440, getHeight() - 40));
}

void PresetSearchOverlay::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.55f));
    auto b = box().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (b, 8.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (b, 8.0f, 1.0f);
    g.setColour (colours::text);
    g.setFont (uiFont (14.0f, true));
    g.drawText (CharPointer_UTF8 ("Søk i presets"), b.reduced (18.0f, 12.0f).removeFromTop (20.0f), Justification::centredLeft);
}

void PresetSearchOverlay::resized()
{
    auto b = box().reduced (18, 12);
    b.removeFromTop (26);
    query.setBounds (b.removeFromTop (30));
    b.removeFromTop (8);
    auto bottom = b.removeFromBottom (28);
    closeBtn.setBounds (bottom.removeFromRight (90));
    countLabel.setBounds (bottom);
    b.removeFromBottom (8);
    list.setBounds (b);
}

//==============================================================================
void PresetBar::SearchButton::paintButton (Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (TextButton::buttonColourId), over, down);
    const auto c = getLocalBounds().toFloat().getCentre();
    const float rad = (float) jmin (getWidth(), getHeight()) * 0.2f;
    g.setColour (findColour (TextButton::textColourOffId).withAlpha (over ? 1.0f : 0.8f));
    g.drawEllipse (c.x - rad - 1.5f, c.y - rad - 1.5f, rad * 2.0f, rad * 2.0f, 1.6f);
    const float d = rad * 0.7071f;
    g.drawLine (c.x - 1.5f + d, c.y - 1.5f + d, c.x + rad * 1.35f, c.y + rad * 1.35f, 2.0f);
}

//==============================================================================
PresetBar::PresetBar (PresetManager& pm) : presets (pm), search (pm)
{
    for (auto* b : { &prevBtn, &nextBtn, &nameBtn, &saveBtn })
        addAndMakeVisible (b);
    addAndMakeVisible (searchBtn);
    searchBtn.setTooltip (CharPointer_UTF8 ("Søk i presets"));
    searchBtn.onClick = [this] { showSearch(); };
    search.onPresetLoaded = [this] { refresh(); if (onPresetLoaded) onPresetLoaded(); };

    auto loaded = [this] { refresh(); if (onPresetLoaded) onPresetLoaded(); };
    prevBtn.onClick = [this, loaded] { presets.step (-1); loaded(); };
    nextBtn.onClick = [this, loaded] { presets.step (1);  loaded(); };
    prevBtn.setTooltip ("Forrige preset");
    nextBtn.setTooltip ("Neste preset");
    nameBtn.onClick = [this] { showMenu(); };
    nameBtn.setTooltip ("Velg preset");
    saveBtn.onClick = [this] { overlay.show (presets.isCurrentFactory() ? String() : presets.getCurrentPresetName()); };
    saveBtn.setTooltip (CharPointer_UTF8 ("Lagre innstillingene som egen preset"));

    overlay.exists = [this] (const String& n) { return presets.userPresetExists (n); };
    overlay.onSave = [this] (const String& n)
    {
        if (! presets.saveUserPreset (n))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Preset",
                                              String (CharPointer_UTF8 ("Kunne ikke lagre preset i "))
                                                  + presets.getUserPresetDirectory().getFullPathName());
        refresh();
    };

    refresh();
    startTimerHz (5); // picks up preset changes from the host (Logic's preset menu)
}

PresetBar::~PresetBar()
{
    for (auto* o : { (Component*) &overlay, (Component*) &search })
        if (auto* p = o->getParentComponent())
            p->removeChildComponent (o);
}

void PresetBar::attachOverlayTo (Component& editor)
{
    editor.addChildComponent (overlay);
    overlay.setBounds (editor.getLocalBounds());
    editor.addChildComponent (search);
    search.setBounds (editor.getLocalBounds());
}

void PresetBar::showSearch()
{
    if (search.getParentComponent() != nullptr)
        search.show();
}

void PresetBar::refresh()
{
    shown = presets.getCurrentPresetName();
    shownFactory = presets.isCurrentFactory();
    nameBtn.setButtonText (shown.isEmpty() ? String ("(ingen preset)") : shown);
}

void PresetBar::timerCallback()
{
    if (presets.getCurrentPresetName() != shown || presets.isCurrentFactory() != shownFactory)
        refresh();
}

void PresetBar::resized()
{
    auto r = getLocalBounds();
    saveBtn.setBounds (r.removeFromRight (62));
    r.removeFromRight (6);
    searchBtn.setBounds (r.removeFromRight (26));
    r.removeFromRight (3);
    prevBtn.setBounds (r.removeFromLeft (26));
    r.removeFromLeft (3);
    nextBtn.setBounds (r.removeFromRight (26));
    r.removeFromRight (3);
    nameBtn.setBounds (r);
}

void PresetBar::showMenu()
{
    auto all = presets.getAllPresets();
    const auto cur = presets.getCurrentPresetName();
    const bool curFactory = presets.isCurrentFactory();

    PopupMenu m;
    m.addItem (5003, CharPointer_UTF8 ("Søk …"));
    m.addSeparator();
    m.addSectionHeader ("Fabrikk-presets");

    // Many factory presets: group "Category – Name" into one submenu per category.
    const String dash (CharPointer_UTF8 (" – "));
    const bool grouped = presets.getNumFactoryPresets() > 30;
    StringArray categories;
    std::vector<PopupMenu> subMenus;
    std::vector<bool> subTicked;

    bool anyUser = false;
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto& e = all[(size_t) i];
        const bool ticked = e.name == cur && e.factory == curFactory;
        if (e.factory && grouped && e.name.contains (dash))
        {
            const auto cat = e.name.upToFirstOccurrenceOf (dash, false, false);
            int idx = categories.indexOf (cat);
            if (idx < 0)
            {
                idx = categories.size();
                categories.add (cat);
                subMenus.emplace_back();
                subTicked.push_back (false);
            }
            subMenus[(size_t) idx].addItem (i + 1, e.name.fromFirstOccurrenceOf (dash, false, false), true, ticked);
            subTicked[(size_t) idx] = subTicked[(size_t) idx] || ticked;
            continue;
        }
        if (grouped && e.factory) { m.addItem (i + 1, e.name, true, ticked); continue; }

        if (! e.factory && ! anyUser)
        {
            for (size_t c = 0; c < subMenus.size(); ++c)
                m.addSubMenu (categories[(int) c], subMenus[c], true, nullptr, subTicked[c]);
            subMenus.clear();
            m.addSeparator();
            m.addSectionHeader ("Mine presets");
            anyUser = true;
        }
        m.addItem (i + 1, e.name, true, ticked);
    }
    for (size_t c = 0; c < subMenus.size(); ++c)
        m.addSubMenu (categories[(int) c], subMenus[c], true, nullptr, subTicked[c]);
    if (! anyUser)
    {
        m.addSeparator();
        m.addSectionHeader ("Mine presets");
        m.addItem (-1, CharPointer_UTF8 ("(ingen ennå – trykk LAGRE)"), false);
    }
    m.addSeparator();
    m.addItem (5000, CharPointer_UTF8 ("Lagre som ny…"));
    m.addItem (5001, String (CharPointer_UTF8 ("Slett «")) + cur + String (CharPointer_UTF8 ("»")),
               ! curFactory && cur.isNotEmpty());
    m.addItem (5002, "Vis preset-mappen i Finder");

    SafePointer<PresetBar> safe (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (nameBtn), [safe, all] (int r)
    {
        if (safe == nullptr)
            return;
        auto& self = *safe;
        if (r >= 1 && r <= (int) all.size())
        {
            self.presets.load (all[(size_t) r - 1]);
            if (self.onPresetLoaded) self.onPresetLoaded();
        }
        else if (r == 5000)
            self.overlay.show ({});
        else if (r == 5003)
        {
            self.showSearch();
            return;
        }
        else if (r == 5001)
            self.presets.deleteUserPreset (self.presets.getCurrentPresetName());
        else if (r == 5002)
        {
            auto dir = self.presets.getUserPresetDirectory();
            dir.createDirectory();
            dir.startAsProcess();
        }
        self.refresh();
    });
}
}
