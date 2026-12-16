// Language of the interface: the plug-in's own choice wins over the Swell Audio app's, and an open window
// is translated again at once (texts set when it was built, combo items, steppers, tooltips).
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <iostream>
#include <stdexcept>

using namespace juce;

namespace
{
void check (bool ok, const String& message)
{
    if (! ok) throw std::runtime_error (message.toStdString());
}

void checkCodes()
{
    check (swell::languageFromCode ("fr") == 1 && swell::languageFromCode (" ES ") == 2, "fr and es codes");
    check (swell::languageFromCode ("en") == 0 && swell::languageFromCode ("de") == 0 && swell::languageFromCode ("") == 0, "anything else is English");
    check (String (swell::languageCode (2)) == "es" && String (swell::languageCode (-1)) == "en", "codes written");
}

void checkPriority()
{
    const auto app = swell::appLanguage();
    swell::setLanguageOverride (-1);
    check (swell::language() == app, "no choice in the plug-in: the app's language");
    swell::setLanguageOverride (1);
    check (swell::language() == swell::Lang::fr, "the plug-in's choice wins");
    check (swell::tr ("Language", "Langue", "Idioma") == "Langue", "tr follows the choice");
    swell::setLanguageOverride (2);
    check (swell::tr ("Language", "Langue", "Idioma") == "Idioma", "tr follows a new choice at once");
    const int before = swell::languageVersion().load();
    swell::setLanguageOverride (0);
    check (swell::languageVersion().load() == before + 1, "each change is counted for the open windows");
}

void checkRetranslator()
{
    swell::setLanguageOverride (0);
    const auto shown = swell::tr ("Chords", "Accords", "Acordes");
    swell::setLanguageOverride (1);
    const swell::Retranslator translate (swell::Lang::en);
    check (translate (shown) == "Accords", "a text from tr() is translated: " + translate (shown));
    check (translate ("Am7") == "Am7" && translate ("120") == "120", "other texts stay as they are");
    check (translate ("Acordes") == "Accords", "found in any language");
}

bool findText (Component& c, const String& wanted)
{
    if (auto* b = dynamic_cast<Button*> (&c); b != nullptr && b->getButtonText() == wanted) return true;
    if (auto* l = dynamic_cast<Label*> (&c); l != nullptr && l->getText() == wanted) return true;
    if (auto* box = dynamic_cast<ComboBox*> (&c))
        for (int i = 0; i < box->getNumItems(); ++i)
            if (box->getItemText (i) == wanted) return true;
    for (auto* child : c.getChildren())
        if (findText (*child, wanted)) return true;
    return false;
}

void checkEditor()
{
    SwellChordMotionProcessor proc;
    swell::setLanguageOverride (0);
    std::unique_ptr<AudioProcessorEditor> base (proc.createEditor());
    auto* editor = dynamic_cast<SwellChordMotionEditor*> (base.get());
    check (editor != nullptr, "editor");
    editor->closeTutorial (false);   // not remembered: the tests leave the user's settings alone
    check (findText (*editor, "Chords") && findText (*editor, "Result") && findText (*editor, "CLEAR"), "English tabs and buttons");

    swell::setLanguageOverride (1);   // as Settings > Language > Français does (without saving the file)
    editor->applyLanguage();
    check (findText (*editor, "Accords") && findText (*editor, String::fromUTF8 ("Résultat")) && findText (*editor, "EFFACER"), "French tabs and buttons");
    check (! findText (*editor, "Chords") && ! findText (*editor, "CLEAR"), "no English left on the tabs");
    check (findText (*editor, swell::tr ("Fewer notes", "Moins de notes", "Menos notas")), "CAPTURE combo items translated");

    swell::setLanguageOverride (2);
    editor->applyLanguage();
    check (findText (*editor, "Acordes") && findText (*editor, "LIMPIAR"), "Spanish after French");

    // The menu offers the languages and the tutorial
    const auto menu = editor->createSettingsMenu();
    bool language = false, tutorial = false;
    for (PopupMenu::MenuItemIterator it (menu, true); it.next();)
    {
        language |= it.getItem().itemID == 602;
        tutorial |= it.getItem().text == "Ver el tutorial de nuevo";
    }
    check (language && tutorial, "Settings menu: languages and tutorial");

    // The guided tour goes through its steps and gives the view back
    editor->startTutorial (5);
    check (editor->isTutorialShowing(), "tutorial shown");
    editor->closeTutorial (false);
    check (! editor->isTutorialShowing(), "tutorial closed");
    swell::setLanguageOverride (0);
}
} // namespace

int main()
{
    ScopedJuceInitialiser_GUI gui;
    swell::Licence::unlockForTesting();
    try
    {
        checkCodes();
        checkPriority();
        checkRetranslator();
        checkEditor();
    }
    catch (const std::exception& e)
    {
        std::cerr << "FAILED: " << e.what() << std::endl;
        return 1;
    }
    std::cout << "Language: all checks passed" << std::endl;
    return 0;
}
