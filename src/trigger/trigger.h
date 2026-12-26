#ifndef TRIGGER_H
#define TRIGGER_H

/* Wait for one physical D or F press; return 0=D, 1=F, or -1 on error. */
// Blocks until KEY_D or KEY_F is pressed globally on any physical keyboard.
// Returns 0 if KEY_D was pressed, 1 if KEY_F was pressed, or -1 on error.
int wait_for_df_trigger(void);

#endif

