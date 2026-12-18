/* ami68x started with no arguments (a double click on its icon), or with
 * --settings / --impostazioni: the settings window, or the Workbench at
 * once when the settings say so (launcher.c) */
#ifndef AMI_LAUNCHER_H
#define AMI_LAUNCHER_H

/* force: the window even when the Workbench would start at once.
 * 0 = *argc and *argv are now the command line to run (the current directory
 * is the Work: folder); 1 = closed, nothing to run; -1 = no window can be
 * opened (no display) */
int launcher(int *argc, char ***argv, int force);

/* ami68x <file>... as Explorer or the Finder starts it: a double click on
 * an .adf, .hdf or .slave, files dropped on its icon, Send To. A disk with
 * C/LoadWB starts as the Workbench, the other disks go into the Workbench
 * of the settings, a Slave (or its icon) starts the game. 0 = *argc and
 * *argv are the command line to run; 1 = done, nothing to run; -1 = not
 * such files: the command line as it is */
int launcher_open(int *argc, char ***argv);

/* a program started from Explorer (a console of its own): the console
 * stays until a key is pressed, so that what it wrote can be read */
void launcher_hold_console(void);

#endif
