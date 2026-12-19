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

/* started with no console (a double click, the Finder): from launcher() or
 * launcher_open() on, what ami68x writes goes into .ami68x/ami68x.log, and
 * a run that ends with a code of 10 or more (an AmigaDOS error, a WHDLoad
 * game that could not start) shows the last lines in a window of the host.
 * launcher_exit_code() says the code the run ends with (before exit());
 * launcher_report() shows them at once (before _exit(), a crash) */
void launcher_exit_code(int code);
/* Windows, ami68x --whdload with no console window (a game the Workbench
 * started): the same, into .ami68x/whdload.log */
void launcher_capture_game(void);
void launcher_report(int code);
/* what ami68x writes goes into a log (no console): 1 */
int launcher_logging(void);

/* every member of an LhA archive (also one inside a self-extracting .run)
 * into the host directory dir (main.c, ami68x -X): 0 = all, 10 = some not,
 * 20 = not an archive; quiet: no summary line */
int host_extract_lha(const char *arcpath, const char *dir, int quiet);

#endif
