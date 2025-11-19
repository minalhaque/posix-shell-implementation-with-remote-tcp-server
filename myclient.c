#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <termios.h>

#define SERVER_PORT 40516  // Assigned port
#define BUFFER_SIZE 4096
#define MAX_USERNAME 64
#define MAX_PASSWORD 64

// Message types
#define MSG_AUTH_REQUEST  0x01
#define MSG_AUTH_RESPONSE 0x02
#define MSG_SHELL_INPUT   0x03
#define MSG_SHELL_OUTPUT  0x04
#define MSG_DISCONNECT    0x05

struct Message {
    uint16_t length;
    uint8_t type;
    char data[BUFFER_SIZE];
};

volatile sig_atomic_t should_exit = 0;

void signal_handler(int sig) {
    (void)sig;
    should_exit = 1;
}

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
        msg->data[total] = '\0';
    } else {
        msg->data[0] = '\0';
    }
    
    return msg->length + 3;
}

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

char* get_password(const char *prompt) {
    static char password[MAX_PASSWORD];
    struct termios old_term, new_term;
    
    printf("%s", prompt);
    fflush(stdout);
    
    tcgetattr(STDIN_FILENO, &old_term);
    new_term = old_term;
    new_term.c_lflag &= ~ECHO;
    tcsetattr(STDIN_FILENO, TCSANOW, &new_term);
    
    if (fgets(password, sizeof(password), stdin) == NULL) {
        password[0] = '\0';
    } else {
        size_t len = strlen(password);
        if (len > 0 && password[len-1] == '\n') {
            password[len-1] = '\0';
        }
    }
    
    tcsetattr(STDIN_FILENO, TCSANOW, &old_term);
    printf("\n");
    
    return password;
}

int authenticate(int sockfd, const char *username, const char *password) {
    char auth_data[MAX_USERNAME + MAX_PASSWORD + 2];
    struct Message msg;
    
    int offset = 0;
    strcpy(auth_data + offset, username);
    offset += strlen(username) + 1;
    strcpy(auth_data + offset, password);
    offset += strlen(password) + 1;
    
    if (write_message(sockfd, MSG_AUTH_REQUEST, auth_data, offset) < 0) {
        fprintf(stderr, "Failed to send authentication request\n");
        return -1;
    }
    
    if (read_message(sockfd, &msg) <= 0) {
        fprintf(stderr, "Failed to read authentication response\n");
        return -1;
    }
    
    if (msg.type != MSG_AUTH_RESPONSE) {
        fprintf(stderr, "Unexpected response type: %d\n", msg.type);
        return -1;
    }
    
    if (msg.length < 1) {
        fprintf(stderr, "Invalid authentication response\n");
        return -1;
    }
    
    uint8_t status = (uint8_t)msg.data[0];
    return (status == 0x00) ? 0 : -1;
}

void run_client_session(int sockfd) {
    fd_set readfds;
    char input_buffer[BUFFER_SIZE];
    struct Message msg;
    
    printf("\n=== Remote Shell Session Started ===\n");
    printf("Type 'exit' to quit\n\n");
    
    while (!should_exit) {
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(sockfd, &readfds);
        
        struct timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;
        
        int ret = select(sockfd + 1, &readfds, NULL, NULL, &timeout);
        
        if (ret < 0) {
            if (errno == EINTR) continue;
            perror("select");
            break;
        } else if (ret == 0) {
            continue;
        }
        
        if (FD_ISSET(STDIN_FILENO, &readfds)) {
            if (fgets(input_buffer, sizeof(input_buffer), stdin) == NULL) {
                break;
            }
            
            if (strncmp(input_buffer, "exit", 4) == 0 && 
                (input_buffer[4] == '\n' || input_buffer[4] == '\0')) {
                write_message(sockfd, MSG_DISCONNECT, NULL, 0);
                break;
            }
            
            int len = strlen(input_buffer);
            if (write_message(sockfd, MSG_SHELL_INPUT, input_buffer, len) < 0) {
                fprintf(stderr, "Failed to send command\n");
                break;
            }
        }
        
        if (FD_ISSET(sockfd, &readfds)) {
            int n = read_message(sockfd, &msg);
            if (n <= 0) {
                printf("\nServer disconnected\n");
                break;
            }
            
            if (msg.type == MSG_SHELL_OUTPUT) {
                fwrite(msg.data, 1, msg.length, stdout);
                fflush(stdout);
            } else if (msg.type == MSG_DISCONNECT) {
                printf("\nServer closed connection\n");
                break;
            }
        }
    }
    
    printf("\n=== Remote Shell Session Ended ===\n");
}

int main(int argc, char *argv[]) {
    int sockfd;
    struct sockaddr_in server_addr;
    struct hostent *host;
    char *server_host = "localhost";
    int server_port = SERVER_PORT;
    char username[MAX_USERNAME] = "";
    char *password;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
            server_host = argv[++i];
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            server_port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-u") == 0 && i + 1 < argc) {
            strncpy(username, argv[++i], MAX_USERNAME - 1);
            username[MAX_USERNAME - 1] = '\0';
        } else {
            printf("Usage: %s [-h host] [-p port] [-u username]\n", argv[0]);
            printf("  -h host     : Server hostname (default: localhost)\n");
            printf("  -p port     : Server port (default: %d)\n", SERVER_PORT);
            printf("  -u username : Username for authentication\n");
            exit(1);
        }
    }
    
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    printf("Remote Shell Client\n");
    printf("===================\n\n");
    
    if (username[0] == '\0') {
        printf("Username: ");
        fflush(stdout);
        if (fgets(username, sizeof(username), stdin) == NULL) {
            fprintf(stderr, "Failed to read username\n");
            exit(1);
        }
        size_t len = strlen(username);
        if (len > 0 && username[len-1] == '\n') {
            username[len-1] = '\0';
        }
    } else {
        printf("Username: %s\n", username);
    }
    
    password = get_password("Password: ");
    
    printf("\nConnecting to %s:%d...\n", server_host, server_port);
    
    host = gethostbyname(server_host);
    if (host == NULL) {
        fprintf(stderr, "Unknown host: %s\n", server_host);
        exit(1);
    }
    
    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        perror("socket");
        exit(1);
    }
    
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    memcpy(&server_addr.sin_addr.s_addr, host->h_addr_list[0], host->h_length);
    server_addr.sin_port = htons(server_port);
    
    if (connect(sockfd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("connect");
        close(sockfd);
        exit(1);
    }
    
    printf("Connected to server\n");
    printf("Authenticating...\n");
    
    if (authenticate(sockfd, username, password) < 0) {
        fprintf(stderr, "\nAuthentication failed\n");
        close(sockfd);
        exit(1);
    }
    
    printf("Authentication successful\n");
    
    memset(password, 0, strlen(password));
    
    run_client_session(sockfd);
    
    close(sockfd);
    
    return 0;
}