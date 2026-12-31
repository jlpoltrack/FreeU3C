/* Bluetooth steps of the console, with a log of everything between our code and the radio core. Addresses and keys are never shown.
 * Pairings are lost at the end. */
#ifndef CONSOLE_BT_H
#define CONSOLE_BT_H

/* The set-up only. */
void bt_step_setup(void);

/* The same, then visible for a minute. */
void bt_step_visible(void);

/* The same, then up to 5 minutes as a gamepad: pairing, reports, and calling the host again after it went away. */
void bt_step_pair(void);

#endif
