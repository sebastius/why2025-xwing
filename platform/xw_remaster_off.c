/* The badge has no GPU: the modern (remaster) flight renderer is left out and the classic
 * 1994/1998 frames go straight to the screen as pixel layers. What remains of the driver is the
 * one duty it has for classic flight: the loading handshake. Renderer resources are ready at once (there
 * are none); the black loading layer ends once the simulation has completed its first view
 * (xw_remaster.c and XwRemasterView_Present do this for the GPU renderer). */
#include "xw_remaster/xw_remaster.h"
#include "xw_runtime/runtime/flight_frame.h"
#include "xw_runtime/runtime/flight_loading.h"
#include "xw_runtime/runtime/presentation.h"
#include "xw_runtime/snapshot/render_capture.h"
#include "xw_runtime/snapshot/render_snapshot.h"

int XwRemaster_Init(void) { return 1; }

void XwRemaster_BeginFrame(const AeronInputSnapshot* input) { (void)input; }

void XwRemaster_Frame(int32_t delta_us) {
	(void)delta_us;
	const XwRenderSnapshot* s = XwRenderSnapshot_Current();
	bool flight = s && s->owner == XW_SNAP_OWNER_FLIGHT && XwPresentation_BaseSource() != XW_PRESENT_FRONTEND &&
				  XwRenderCapture_IsCurrentWorld(&s->key) && s->world_valid && s->hud_valid;
	if (!XwFlightLoading_Active())
		return;
	if (!XwFlightLoading_ResourcesReady()) {
		XwFlightLoading_SetResourcesReady(true);
		return;
	}
	if (flight) {
		XwFlightLoading_End();
		XwFlightFrame_ResumeClock();
	}
}

XwRemasterStatus XwRemaster_Status(void) {
	return (XwRemasterStatus) { .requested = XW_RENDERER_CLASSIC, .effective = XW_RENDERER_CLASSIC };
}

void XwRemaster_Shutdown(void) {}
