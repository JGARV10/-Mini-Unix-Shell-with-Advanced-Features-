#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>

#define MAX_CMD_LEN 1024
#define MAX_ARGS 100
#define MAX_HISTORY 100

char* history[MAX_HISTORY];
int history_count = 0;

void add_to_history(char* cmd) {
    if (history_count < MAX_HISTORY) {
        history[history_count++] = strdup(cmd);
    }
}

void print_history() {
    for (int i = 0; i < history_count; i++) {
        printf("%d: %s\n", i + 1, history[i]);
    }
}

void trim(char* str) {
    while (*str == ' ') str++;
    char* end = str + strlen(str) - 1;
    while (end > str && (*end == ' ' || *end == '\n')) *end-- = '\0';
}

void parse_args(char* cmd, char* args[], char** in_file, char** out_file, int* append) {
    *in_file = NULL;
    *out_file = NULL;
    *append = 0;
    int i = 0;
    char* token = strtok(cmd, " ");
    while (token) {
        if (strcmp(token, "<") == 0) {
            token = strtok(NULL, " ");
            *in_file = token;
        } else if (strcmp(token, ">>") == 0) {
            token = strtok(NULL, " ");
            *out_file = token;
            *append = 1;
        } else if (strcmp(token, ">") == 0) {
            token = strtok(NULL, " ");
            *out_file = token;
            *append = 0;
        } else {
            args[i++] = token;
        }
        token = strtok(NULL, " ");
    }
    args[i] = NULL;
}

int main() {
    char input[MAX_CMD_LEN];
    signal(SIGINT, SIG_IGN); // Ignore Ctrl+C

    while (1) {
        char cwd[1024];
        getcwd(cwd, sizeof(cwd));
        printf("📂 %s\nmyShell$ ", cwd);

        if (fgets(input, sizeof(input), stdin) == NULL) break;
        input[strcspn(input, "\n")] = 0;
        if (strlen(input) == 0) continue;

        add_to_history(input);

        int background = 0;
        if (input[strlen(input) - 1] == '&') {
            background = 1;
            input[strlen(input) - 1] = '\0';
        }

        // Split input into piped commands
        char* commands[MAX_ARGS];
        int num_cmds = 0;
        char* cmd = strtok(input, "|");
        while (cmd != NULL && num_cmds < MAX_ARGS - 1) {
            trim(cmd);
            commands[num_cmds++] = cmd;
            cmd = strtok(NULL, "|");
        }
        commands[num_cmds] = NULL;

        int in_fd = 0;
        int pipe_fd[2];

        for (int i = 0; i < num_cmds; i++) {
            char* in_file = NULL;
            char* out_file = NULL;
            int append = 0;
            char* args[MAX_ARGS];

            parse_args(commands[i], args, &in_file, &out_file, &append);
            if (args[0] == NULL) continue;

            // Built-in commands (only in non-piped case)
            if (num_cmds == 1) {
                if (strcmp(args[0], "cd") == 0) {
                    if (args[1]) {
                        if (chdir(args[1]) != 0) perror("cd");
                    } else {
                        fprintf(stderr, "cd: missing argument\n");
                    }
                    continue;
                } else if (strcmp(args[0], "exit") == 0) {
                    printf("👋 Exiting myShell...\n");
                    goto cleanup;
                } else if (strcmp(args[0], "history") == 0) {
                    print_history();
                    continue;
                }
            }

            if (i < num_cmds - 1) {
                if (pipe(pipe_fd) == -1) {
                    perror("pipe");
                    break;
                }
            }

            pid_t pid = fork();
            if (pid == 0) {
                // Child
                if (in_fd != 0) {
                    dup2(in_fd, STDIN_FILENO);
                    close(in_fd);
                }

                if (i < num_cmds - 1) {
                    dup2(pipe_fd[1], STDOUT_FILENO);
                    close(pipe_fd[0]);
                    close(pipe_fd[1]);
                }

                // Redirection
                if (in_file) {
                    int f = open(in_file, O_RDONLY);
                    if (f < 0) {
                        perror("Input file");
                        exit(1);
                    }
                    dup2(f, STDIN_FILENO);
                    close(f);
                }
                if (out_file) {
                    int flags = O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC);
                    int f = open(out_file, flags, 0644);
                    if (f < 0) {
                        perror("Output file");
                        exit(1);
                    }
                    dup2(f, STDOUT_FILENO);
                    close(f);
                }

                execvp(args[0], args);
                perror("execvp");
                exit(1);
            } else if (pid < 0) {
                perror("fork");
            } else {
                if (!background) waitpid(pid, NULL, 0);
                if (in_fd != 0) close(in_fd);
                if (i < num_cmds - 1) {
                    close(pipe_fd[1]);
                    in_fd = pipe_fd[0];
                }
            }
        }
    }

cleanup:
    for (int i = 0; i < history_count; i++) {
        free(history[i]);
    }
    return 0;
}
