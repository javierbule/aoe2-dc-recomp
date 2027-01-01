#ifndef DC_NET_GUARD_H
#define DC_NET_GUARD_H

/* An SH4 takes no interrupt while the mask of SR is 15 (SH7750, 5.6.2). Flycast
 * does with its broadband adapter: its network thread writes what is pending
 * with no lock, against the thread that runs the program. KOS would save the
 * registers over those of the interrupt under way. While this is on, such an
 * interrupt goes back at once. In a console it is never one of them. */
void dc_net_guard_start(void);
void dc_net_guard_stop(void);
unsigned dc_net_guard_count(void); /* how many went back */

#endif
