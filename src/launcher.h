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

#endif
