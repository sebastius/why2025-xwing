/* The settings menu and setup screens of OpenXW draw with Aeron's GPU UI. Without a GPU they are left
 * out: game folders come from the command line or config.yaml, settings from config.yaml. */
#include "xw_app/setup_ui.h"
#include "xw_app/settings/settings.h"
#include "xw_app/ui.h"

#include <aeron/log.h>
#include <stdio.h>

bool XwAppUi_Init(XwAppUi* ui, const char* font, char* error, size_t capacity) {
	(void)font;
	(void)error;
	(void)capacity;
	ui->context = NULL;
	return true;
}
void XwAppUi_Shutdown(XwAppUi* ui) { (void)ui; }
AeronUiContext* XwAppUi_Context(XwAppUi* ui) { return ui->context; }

XwSetupResult XwSetupUi_Recover(XwAppUi* ui, char* error, size_t capacity) {
	(void)ui;
	Aeron_LogError("xw.setup", "config.yaml could not be read: %s", error);
	snprintf(error, capacity, "config.yaml could not be read; delete it to start with defaults");
	return XW_SETUP_ERROR;
}

XwSetupResult XwSetupUi_Run(XwAppUi* ui, XwInstallationSet* installations, bool override93, bool override94,
							bool override98, char* error, size_t capacity) {
	(void)ui;
	(void)installations;
	(void)override93;
	(void)override94;
	(void)override98;
	if (!error[0])
		snprintf(error, capacity, "no usable X-Wing installation: give --xw94-data <folder or CD image>");
	return XW_SETUP_ERROR;
}

bool XwSettingsMenu_Init(XwAppUi* ui, char* error, size_t capacity) {
	(void)ui;
	(void)error;
	(void)capacity;
	return true;
}
void XwSettingsMenu_Shutdown(void) {}
void XwSettingsMenu_FlushForExit(void) {}
bool XwSettingsMenu_Open(void) { return false; }
bool XwSettingsMenu_CapturesKeyboard(void) { return false; }
void XwSettingsMenu_Show(void) {}
void XwSettingsMenu_RequestClose(void) {}
void XwSettingsMenu_ReportError(const char* error) { Aeron_LogError("xw.settings", "%s", error); }
bool XwSettingsMenu_BeginFrame(const AeronInputSnapshot* input) {
	(void)input;
	return false;
}
bool XwSettingsMenu_ConsumeRuntimeRequest(void) { return false; }
void XwSettingsMenu_Frame(const AeronInputSnapshot* input, float seconds) {
	(void)input;
	(void)seconds;
}
