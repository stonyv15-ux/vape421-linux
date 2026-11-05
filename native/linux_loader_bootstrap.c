#include "loader_bootstrap.h"
#include "vape421_native.h"

/* Linux uses the existing direct/standalone mode. The Windows controller's
 * named-memory protocol is intentionally confined to loader_bootstrap.c. */
int vape_loader_bootstrap_initialize(void) { return 1; }
const char *vape_loader_access_token(void) { return "0"; }
int vape_loader_bootstrap_failed(void) { return 0; }
void vape_loader_report_progress(int step) { vape_log(L"loading step %d", step); }
void vape_loader_report_completed(void) { vape_log(L"loading completed"); }
void vape_loader_report_failure(const char *message) { vape_log(L"loading failed: %hs", message); }
void vape_loader_bootstrap_clear(void) {}
