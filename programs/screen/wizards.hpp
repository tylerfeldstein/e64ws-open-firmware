// What wizards.cpp offers besides the Menus members menu.hpp declares for it (open_wizards, wizards_count,
// open_connectivity_wizard).
#pragma once

#include <functional>

#include "menu.hpp"

namespace coffee {

// SetupWizard.qml. FROM_MENU as WizardsMenu opens it (true) or as MainScreen.qml does by itself (false): its
// Component.onCompleted opens it while the setting System.SetupWizard.State is NotRun (unset is NotRun), its
// productionLineTestCompleted given, and again 48 hours after a "Remind me" (REMINDER_REQUESTED, its
// reminderRequested) [firmware]. That start is the main screen's to make.
void open_setup_wizard(Menus& m, long now_ms, bool from_menu, std::function<void(long)> reminder_requested = nullptr);

// DialInWizardHelper::proposedDdCalculate (libNgxUi.so ELF 0x2c4b34) for the E64 WS, model type 1 ("Cube"): the
// distance in whole µm for a brew weight in mg and a roast degree 0 Light, 1 Medium, 2 Dark; -1 for a roast degree
// outside 0..2.
long proposed_dd_um(long brew_weight_mg, int roast_degree);

}  // namespace coffee
