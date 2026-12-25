#pragma once
#include <stdbool.h>
/* N64 fighter ground shadows only; defaultON. Does not change body,
 * invisibility/silhouette effects, frame preparation, actors or gameplay. */
void ki_n64_fighter_shadows_set(bool enabled);
unsigned ki_n64_fighter_shadows_get(void);
