#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#define SERVER_PORT "9000"
#define DATA_FILE "/var/tmp/aesdsocketdata"
#define RECEIVE_BUFFER_SIZE 4096

static volatile sig_atomic_t caught_signal;

static void signal_handler(int signal_number)
{
    caught_signal = signal_number;
}

static bool install_signal_handlers(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = signal_handler;
    if (sigemptyset(&action.sa_mask) == -1)
    {
        syslog(LOG_ERR, "sigemptyset failed: %s", strerror(errno));
        return false;
    }

    if (sigaction(SIGINT, &action, NULL) == -1 ||
        sigaction(SIGTERM, &action, NULL) == -1)
    {
        syslog(LOG_ERR, "sigaction failed: %s", strerror(errno));
        return false;
    }

    action.sa_handler = SIG_IGN;
    if (sigaction(SIGPIPE, &action, NULL) == -1)
    {
        syslog(LOG_ERR, "Unable to ignore SIGPIPE: %s", strerror(errno));
        return false;
    }

    return true;
}

static int create_listening_socket(void)
{
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    int result = getaddrinfo(NULL, SERVER_PORT, &hints, &addresses);
    if (result != 0)
    {
        syslog(LOG_ERR, "getaddrinfo failed: %s", gai_strerror(result));
        return -1;
    }

    int server_fd = socket(addresses->ai_family, addresses->ai_socktype,
                           addresses->ai_protocol);
    if (server_fd == -1)
    {
        syslog(LOG_ERR, "socket failed: %s", strerror(errno));
        freeaddrinfo(addresses);
        return -1;
    }

    int reuse_address = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_address,
                   sizeof(reuse_address)) == -1)
    {
        syslog(LOG_ERR, "setsockopt failed: %s", strerror(errno));
        close(server_fd);
        freeaddrinfo(addresses);
        return -1;
    }

    if (bind(server_fd, addresses->ai_addr, addresses->ai_addrlen) == -1)
    {
        syslog(LOG_ERR, "bind failed: %s", strerror(errno));
        close(server_fd);
        freeaddrinfo(addresses);
        return -1;
    }
    freeaddrinfo(addresses);

    if (listen(server_fd, SOMAXCONN) == -1)
    {
        syslog(LOG_ERR, "listen failed: %s", strerror(errno));
        close(server_fd);
        return -1;
    }

    return server_fd;
}

static int daemonize_after_bind(void)
{
    pid_t child = fork();
    if (child == -1)
    {
        syslog(LOG_ERR, "fork failed: %s", strerror(errno));
        return -1;
    }
    if (child > 0)
    {
        return 1;
    }

    if (setsid() == -1)
    {
        syslog(LOG_ERR, "setsid failed: %s", strerror(errno));
        return -1;
    }
    if (chdir("/") == -1)
    {
        syslog(LOG_ERR, "chdir failed: %s", strerror(errno));
        return -1;
    }
    umask(0);

    int null_fd = open("/dev/null", O_RDWR);
    if (null_fd == -1)
    {
        syslog(LOG_ERR, "Unable to open /dev/null: %s", strerror(errno));
        return -1;
    }
    for (int fd = STDIN_FILENO; fd <= STDERR_FILENO; ++fd)
    {
        if (dup2(null_fd, fd) == -1)
        {
            syslog(LOG_ERR, "dup2 failed: %s", strerror(errno));
            if (null_fd > STDERR_FILENO)
            {
                close(null_fd);
            }
            return -1;
        }
    }
    if (null_fd > STDERR_FILENO)
    {
        close(null_fd);
    }

    return 0;
}

static bool append_packet(const char *packet, size_t packet_length)
{
    int data_fd = open(DATA_FILE, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                       0644);
    if (data_fd == -1)
    {
        syslog(LOG_ERR, "Unable to open %s: %s", DATA_FILE, strerror(errno));
        return false;
    }

    size_t written = 0;
    while (written < packet_length)
    {
        ssize_t result = write(data_fd, packet + written,
                               packet_length - written);
        if (result == -1 && errno == EINTR)
        {
            continue;
        }
        if (result <= 0)
        {
            syslog(LOG_ERR, "Unable to write %s: %s", DATA_FILE,
                   result == 0 ? "write returned zero" : strerror(errno));
            close(data_fd);
            return false;
        }
        written += (size_t)result;
    }

    if (close(data_fd) == -1)
    {
        syslog(LOG_ERR, "Unable to close %s: %s", DATA_FILE, strerror(errno));
        return false;
    }
    return true;
}

static bool send_all(int client_fd, const char *buffer, size_t length)
{
    size_t sent = 0;
    while (sent < length)
    {
        ssize_t result = send(client_fd, buffer + sent, length - sent,
                              MSG_NOSIGNAL);
        if (result == -1 && errno == EINTR)
        {
            continue;
        }
        if (result <= 0)
        {
            return false;
        }
        sent += (size_t)result;
    }
    return true;
}

static bool send_file_to_client(int client_fd)
{
    int data_fd = open(DATA_FILE, O_RDONLY | O_CLOEXEC);
    if (data_fd == -1)
    {
        syslog(LOG_ERR, "Unable to open %s for reading: %s", DATA_FILE,
               strerror(errno));
        return false;
    }

    char buffer[RECEIVE_BUFFER_SIZE];
    bool success = true;
    for (;;)
    {
        ssize_t bytes_read = read(data_fd, buffer, sizeof(buffer));
        if (bytes_read == -1 && errno == EINTR)
        {
            continue;
        }
        if (bytes_read == 0)
        {
            break;
        }
        if (bytes_read == -1)
        {
            syslog(LOG_ERR, "Unable to read %s: %s", DATA_FILE,
                   strerror(errno));
            success = false;
            break;
        }
        if (!send_all(client_fd, buffer, (size_t)bytes_read))
        {
            syslog(LOG_ERR, "Unable to send file contents to client: %s",
                   strerror(errno));
            success = false;
            break;
        }
    }

    if (close(data_fd) == -1)
    {
        syslog(LOG_ERR, "Unable to close %s: %s", DATA_FILE, strerror(errno));
        success = false;
    }
    return success;
}

static bool append_packet_byte(char **packet, size_t *length,
                               size_t *capacity, char byte)
{
    if (*length == *capacity)
    {
        size_t new_capacity = *capacity == 0 ? RECEIVE_BUFFER_SIZE : *capacity * 2;
        if (new_capacity < *capacity)
        {
            syslog(LOG_ERR, "Packet is too large to buffer");
            return false;
        }
        char *new_packet = realloc(*packet, new_capacity);
        if (new_packet == NULL)
        {
            syslog(LOG_ERR, "Unable to allocate packet buffer");
            return false;
        }
        *packet = new_packet;
        *capacity = new_capacity;
    }
    (*packet)[(*length)++] = byte;
    return true;
}

static void handle_client(int client_fd, const char *client_address)
{
    char receive_buffer[RECEIVE_BUFFER_SIZE];
    char *packet = NULL;
    size_t packet_length = 0;
    size_t packet_capacity = 0;
    bool connection_ok = true;

    while (!caught_signal && connection_ok)
    {
        ssize_t bytes_received = recv(client_fd, receive_buffer,
                                      sizeof(receive_buffer), 0);
        if (bytes_received == -1 && errno == EINTR)
        {
            if (caught_signal)
            {
                break;
            }
            continue;
        }
        if (bytes_received == 0)
        {
            break;
        }
        if (bytes_received == -1)
        {
            syslog(LOG_ERR, "recv failed for %s: %s", client_address,
                   strerror(errno));
            break;
        }

        for (ssize_t i = 0; i < bytes_received; ++i)
        {
            if (!append_packet_byte(&packet, &packet_length, &packet_capacity,
                                    receive_buffer[i]))
            {
                connection_ok = false;
                break;
            }
            if (receive_buffer[i] == '\n')
            {
                if (!append_packet(packet, packet_length) ||
                    !send_file_to_client(client_fd))
                {
                    connection_ok = false;
                    break;
                }
                packet_length = 0;
            }
        }
    }

    free(packet);
    if (close(client_fd) == -1)
    {
        syslog(LOG_ERR, "Unable to close client connection: %s",
               strerror(errno));
    }
    syslog(LOG_INFO, "Closed connection from %s", client_address);
}

int main(int argc, char *argv[])
{
    bool daemon_mode = false;
    if (argc == 2 && strcmp(argv[1], "-d") == 0)
    {
        daemon_mode = true;
    }
    else if (argc != 1)
    {
        fprintf(stderr, "Usage: %s [-d]\n", argv[0]);
        return -1;
    }

    openlog("aesdsocket", LOG_PID, LOG_USER);
    if (!install_signal_handlers())
    {
        closelog();
        return -1;
    }

    int server_fd = create_listening_socket();
    if (server_fd == -1)
    {
        closelog();
        return -1;
    }

    if (daemon_mode)
    {
        int daemon_result = daemonize_after_bind();
        if (daemon_result == -1)
        {
            close(server_fd);
            closelog();
            return -1;
        }
        if (daemon_result == 1)
        {
            close(server_fd);
            closelog();
            return 0;
        }
    }

    int exit_status = 0;
    while (!caught_signal)
    {
        struct sockaddr_in client;
        socklen_t client_length = sizeof(client);
        int client_fd = accept(server_fd, (struct sockaddr *)&client,
                               &client_length);
        if (client_fd == -1)
        {
            if (errno == EINTR && caught_signal)
            {
                break;
            }
            if (errno == EINTR)
            {
                continue;
            }
            syslog(LOG_ERR, "accept failed: %s", strerror(errno));
            exit_status = -1;
            break;
        }

        char client_address[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &client.sin_addr, client_address,
                      sizeof(client_address)) == NULL)
        {
            syslog(LOG_ERR, "inet_ntop failed: %s", strerror(errno));
            strcpy(client_address, "unknown");
        }
        syslog(LOG_INFO, "Accepted connection from %s", client_address);
        handle_client(client_fd, client_address);
    }

    if (caught_signal)
    {
        syslog(LOG_INFO, "Caught signal, exiting");
    }
    if (close(server_fd) == -1)
    {
        syslog(LOG_ERR, "Unable to close listening socket: %s",
               strerror(errno));
        exit_status = -1;
    }
    if (unlink(DATA_FILE) == -1 && errno != ENOENT)
    {
        syslog(LOG_ERR, "Unable to remove %s: %s", DATA_FILE, strerror(errno));
        exit_status = -1;
    }
    closelog();
    return exit_status;
}
