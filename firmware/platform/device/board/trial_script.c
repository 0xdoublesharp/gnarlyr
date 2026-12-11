#include "trial_module.h"

#ifdef ECHO_DEBUG_LOOP
#include <string.h>

#include "app/debug_loop.h"
#include "debug_runner_state.h"
#include "hal/system.h"
#include "usb_session.h"

void trial_start_script(UsbShared *shared)
{
    if (!shared->script_pending) {
        return;
    }
    shared->script_pending = false;
    bool restart = shared->flash_rewritten;
    const TrialBootModuleEntry *module =
        restart ? NULL : hal_system_load_module(TRIAL_BOOT_MODULE_NUMBER);
    if (module != NULL) {
        module->load_script(shared->script_bytes);
        return;
    }
    DebugScriptRun *run = debug_runner_script();
    memset(run, 0, sizeof *run);
    debug_runner_note_state(restart ? DEBUG_SCRIPT_REFUSED_RESTART_PENDING : DEBUG_SCRIPT_ABORTED);
    if (!restart) {
        hal_system_usb_reconnect();
    }
}
#endif
