#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE
#define _DEFAULT_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <pty.h>
#include <utmp.h>
#include <termios.h>

#define SERVER_PORT 40516  // Assigned port
#define MAX_CLIENTS 10
#define BUFFER_SIZE 4096
#define MAX_USERNAME 64
#define MAX_PASSWORD 64

// Message types
#define MSG_AUTH_REQUEST  0x01
#define MSG_AUTH_RESPONSE 0x02
#define MSG_SHELL_INPUT   0x03
#define MSG_SHELL_OUTPUT  0x04
#define MSG_DISCONNECT    0x05

// User database
struct User {
    char username[MAX_USERNAME];
    char password[MAX_PASSWORD];
};

struct User users[] = {
    {"test", "test"},
    {"admin", "admin123"},
    {"student", "pass123"},
    {"", ""}
};

// Protocol message structure
struct Message {
    uint16_t length;
    uint8_t type;
    char data[BUFFER_SIZE];
};

// Function prototypes
void daemon_init(void);
void sigchld_handler(int sig);
int authenticate(const char *username, const char *password);
int read_message(int sockfd, struct Message *msg);
int write_message(int sockfd, uint8_t type, const char *data, int len);
void handle_client(int client_sock, struct sockaddr_in *client_addr);
void run_shell_session(int client_sock, int pty_master);

// SIGCHLD handler
void sigchld_handler(int sig) {
    (void)sig;
    int saved_errno = errno;
    int status;
    while (waitpid(-1, &status, WNOHANG) > 0);
    errno = saved_errno;
}

// Daemon initialization
void daemon_init(void) {
    pid_t pid;
    struct sigaction sa;
    
    if ((pid = fork()) < 0) {
        perror("fork");
        exit(1);
    } else if (pid > 0) {
        printf("Server daemon started with PID: %d\n", pid);
        exit(0);
    }
    
    setsid();
    chdir("/");
    umask(0);
    
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    if (sigaction(SIGCHLD, &sa, NULL) < 0) {
        perror("sigaction");
        exit(1);
    }
    
    signal(SIGPIPE, SIG_IGN);
}

// Authenticate user
int authenticate(const char *username, const char *password) {
    for (int i = 0; users[i].username[0] != '\0'; i++) {
        if (strcmp(users[i].username, username) == 0 &&
            strcmp(users[i].password, password) == 0) {
            return 1;
        }
    }
    return 0;
}

// Read protocol message
int read_message(int sockfd, struct Message *msg) {
    uint16_t net_length;
    ssize_t n;
    
    n = read(sockfd, &net_length, 2);
    if (n != 2) return (n == 0) ? 0 : -1;
    
    msg->length = ntohs(net_length);
    
    if (msg->length > BUFFER_SIZE) {
        fprintf(stderr, "Message too large: %d bytes\n", msg->length);
        return -1;
    }
    
    n = read(sockfd, &msg->type, 1);
    if (n != 1) return -1;
    
    if (msg->length > 0) {
        int total = 0;
        while (total < msg->length) {
            n = read(sockfd, msg->data + total, msg->length - total);
            if (n <= 0) return -1;
            total += n;
        }
        msg->data[total] = '\0';  // Null terminate
    } else {
        msg->data[0] = '\0';
    }
    
    return msg->length + 3;
}

// Write protocol message
int write_message(int sockfd, uint8_t type, const char *data, int len) {
    uint16_t net_length = htons(len);
    ssize_t n;
    
    n = write(sockfd, &net_length, 2);
    if (n != 2) return -1;
    
    n = write(sockfd, &type, 1);
    if (n != 1) return -1;
    
    if (len > 0) {
        int total = 0;
        while (total < len) {
            n = write(sockfd, data + total, len - total);
            if (n <= 0) return -1;
            total += n;
        }
    }
    
    return len + 3;
}

// Run shell session
void run_shell_session(int client_sock, int pty_master) {
    fd_set readfds;
    char buffer[BUFFER_SIZE];
    ssize_t n;
    struct Message msg;
    struct timeval timeout;
    
    while (1) {
        FD_ZERO(&readfds);
        FD_SET(client_sock, &readfds);
        FD_SET(pty_master, &readfds);
        
        int maxfd = (client_sock > pty_master) ? client_sock : pty_master;
        
        timeout.tv_sec = 300;
        timeout.tv_usec = 0;
        
        int ret = select(maxfd + 1, &readfds, NULL, NULL, &timeout);
        
        if (ret < 0) {
            if (errno == EINTR) continue;
            break;
        } else if (ret == 0) {
            break;
        }
        
        if (FD_ISSET(client_sock, &readfds)) {
            n = read_message(client_sock, &msg);
            if (n <= 0) break;
            
            if (msg.type == MSG_SHELL_INPUT) {
                ssize_t written = write(pty_master, msg.data, msg.length);
                if (written < 0) break;
            } else if (msg.type == MSG_DISCONNECT) {
                break;
            }
        }
        
        if (FD_ISSET(pty_master, &readfds)) {
            n = read(pty_master, buffer, sizeof(buffer) - 1);
            if (n <= 0) break;
            
            if (write_message(client_sock, MSG_SHELL_OUTPUT, buffer, n) < 0) {
                break;
            }
        }
    }
}

// Handle client
void handle_client(int client_sock, struct sockaddr_in *client_addr) {
    struct Message msg;
    char username[MAX_USERNAME];
    char password[MAX_PASSWORD];
    uint8_t auth_status;
    char *client_ip = inet_ntoa(client_addr->sin_addr);
    
    printf("Client connected from %s:%d\n", client_ip, ntohs(client_addr->sin_port));
    
    if (read_message(client_sock, &msg) <= 0) {
        fprintf(stderr, "Failed to read auth request from %s\n", client_ip);
        close(client_sock);
        exit(1);
    }
    
    if (msg.type != MSG_AUTH_REQUEST) {
        fprintf(stderr, "Invalid message type from %s\n", client_ip);
        close(client_sock);
        exit(1);
    }
    
    strncpy(username, msg.data, MAX_USERNAME - 1);
    username[MAX_USERNAME - 1] = '\0';
    
    int pass_offset = strlen(username) + 1;
    if (pass_offset >= msg.length) {
        fprintf(stderr, "Malformed auth request from %s\n", client_ip);
        close(client_sock);
        exit(1);
    }
    
    strncpy(password, msg.data + pass_offset, MAX_PASSWORD - 1);
    password[MAX_PASSWORD - 1] = '\0';
    
    printf("Authentication attempt: user=%s from %s\n", username, client_ip);
    
    if (authenticate(username, password)) {
        printf("Authentication successful: user=%s from %s\n", username, client_ip);
        
        auth_status = 0x00;
        if (write_message(client_sock, MSG_AUTH_RESPONSE, (char*)&auth_status, 1) < 0) {
            close(client_sock);
            exit(1);
        }
        
        int pty_master, pty_slave;
        char pty_name[256];
        pid_t shell_pid;
        
        if (openpty(&pty_master, &pty_slave, pty_name, NULL, NULL) < 0) {
            perror("openpty");
            close(client_sock);
            exit(1);
        }
        
        int flags = fcntl(pty_master, F_GETFL, 0);
        fcntl(pty_master, F_SETFL, flags | O_NONBLOCK);
        
        shell_pid = fork();
        if (shell_pid < 0) {
            perror("fork shell");
            close(pty_master);
            close(pty_slave);
            close(client_sock);
            exit(1);
        }
        
        if (shell_pid == 0) {
            close(pty_master);
            close(client_sock);
            
            setsid();
            ioctl(pty_slave, TIOCSCTTY, 0);
            
            dup2(pty_slave, STDIN_FILENO);
            dup2(pty_slave, STDOUT_FILENO);
            dup2(pty_slave, STDERR_FILENO);
            
            if (pty_slave > 2) {
                close(pty_slave);
            }
            
            setenv("TERM", "xterm", 1);
            setenv("USER", username, 1);
            
            execl("./myshell", "myshell", (char*)NULL);
            execl("/bin/bash", "bash", (char*)NULL);
            
            perror("execl");
            exit(1);
        }
        
        close(pty_slave);
        
        printf("Shell session started for user=%s, shell_pid=%d\n", username, shell_pid);
        
        run_shell_session(client_sock, pty_master);
        
        printf("Shell session ended for user=%s\n", username);
        
        close(pty_master);
        kill(shell_pid, SIGTERM);
        
        int status;
        for (int i = 0; i < 10; i++) {
            if (waitpid(shell_pid, &status, WNOHANG) > 0) break;
            usleep(100000);
        }
        
        kill(shell_pid, SIGKILL);
        waitpid(shell_pid, &status, 0);
        
    } else {
        printf("Authentication failed: user=%s from %s\n", username, client_ip);
        
        auth_status = 0x01;
        write_message(client_sock, MSG_AUTH_RESPONSE, (char*)&auth_status, 1);
        
        sleep(2);
    }
    
    close(client_sock);
    printf("Client disconnected from %s\n", client_ip);
    exit(0);
}

int main(int argc, char *argv[]) {
    int server_sock, client_sock;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len;
    int port = SERVER_PORT;
    int foreground = 0;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-f") == 0) {
            foreground = 1;
        } else {
            printf("Usage: %s [-p port] [-f]\n", argv[0]);
            printf("  -p port  : Listen on specified port (default: %d)\n", SERVER_PORT);
            printf("  -f       : Run in foreground (don't daemonize)\n");
            exit(1);
        }
    }
    
    if ((server_sock = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket");
        exit(1);
    }
    
    int opt = 1;
    if (setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        exit(1);
    }
    
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    server_addr.sin_port = htons(port);
    
    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("bind");
        close(server_sock);
        exit(1);
    }
    
    if (listen(server_sock, MAX_CLIENTS) < 0) {
        perror("listen");
        close(server_sock);
        exit(1);
    }
    
    printf("Remote Shell Server starting...\n");
    printf("Listening on port %d\n", port);
    printf("Configured users:\n");
    for (int i = 0; users[i].username[0] != '\0'; i++) {
        printf("  - %s\n", users[i].username);
    }
    
    if (!foreground) {
        printf("Becoming daemon...\n");
        daemon_init();
    } else {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = sigchld_handler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
        sigaction(SIGCHLD, &sa, NULL);
        signal(SIGPIPE, SIG_IGN);
        printf("Running in foreground mode...\n");
    }
    
    while (1) {
        client_len = sizeof(client_addr);
        client_sock = accept(server_sock, (struct sockaddr*)&client_addr, &client_len);
        
        if (client_sock < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            continue;
        }
        
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork client handler");
            close(client_sock);
            continue;
        }
        
        if (pid == 0) {
            close(server_sock);
            handle_client(client_sock, &client_addr);
            exit(0);
        }
        
        close(client_sock);
    }
    
    close(server_sock);
    return 0;
}