/* Measurements of the console image that need nobody at the pad. Each prints its result. */
#ifndef CONSOLE_PROBE_H
#define CONSOLE_PROBE_H

/* Battery: charger's pin over 12 s, raw readings with several waits, and the factory's scale. */
void probe_battery(void);

#endif
