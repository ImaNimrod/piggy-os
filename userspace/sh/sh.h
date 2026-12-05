#ifndef _SH_H
#define _SH_H

extern char* cwd;
extern bool is_interactive;
extern int last_status;
extern int shell_argc;
extern char** shell_argv;
extern char* shell_name;
extern pid_t shell_pgid;

#endif /* _SH_H */
