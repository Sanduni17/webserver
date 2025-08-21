#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>//for windows network programming socket communication
#include <windows.h>//Various Windows specific functions and definitions.
#include <time.h>
#include <process.h> //for multithreading(_beginthread)

#define PORT 8080
#define BACKLOG 10 //Maximum number of pending connections
#define BUF_SIZE 1024 //Buffer size reading files

void init_winsock();
void cleanup_winsock();
const char* get_mime_type(const char *filename);
void get_timestamp(char *buffer, size_t buffer_size);
void serve_file(SOCKET client_sock, const char *filename);
void handle_client(void *client_sock_ptr);

//for network communication in Windows
void init_winsock() {
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        perror("WSAStartup failed");
        exit(1);
    }
}

//clean up Winsock when done
void cleanup_winsock() {
    WSACleanup();
}

//get MIME type of a file based on its extension
const char* get_mime_type(const char *filename) {
    const char *ext = strrchr(filename, '.');

    if (ext) {
        if (strcmp(ext, ".html") == 0 || strcmp(ext, ".htm") == 0) return "text/html";
        if (strcmp(ext, ".css") == 0) return "text/css";
        if (strcmp(ext, ".png") == 0) return "image/png";
        if (strcmp(ext, ".mp4") == 0) return "video/mp4";
        if (strcmp(ext, ".mp3") == 0) return "audio/mpeg";
        if (strcmp(ext, ".txt") == 0) return "text/plain";
    }

    //log unsupported file extension if extension is not recognized
    if (ext) {
        char timestamp[20];
        get_timestamp(timestamp, sizeof(timestamp));
        printf("[%s] Unsupported file extension requested: %s\n", timestamp, ext);
    }
    return NULL;
}

//get current timestamp with date and time store in a buffer
void get_timestamp(char *buffer, size_t buffer_size) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(buffer, buffer_size, "%Y-%m-%d %H:%M:%S", t);  
}

//serve files to client
void serve_file(SOCKET client_sock, const char *filename) {
    char timestamp[20];
    get_timestamp(timestamp, sizeof(timestamp));
    printf("[%s] Attempting to open file: %s\n", timestamp, filename);

    //if MIME type is not supported
    const char *mime_type = get_mime_type(filename);
    if (mime_type == NULL) {
        const char *unsupported_page = "HTTP/1.1 415 Unsupported Media Type\r\nContent-Type: text/html\r\n\r\n<html><body><h1>415 Unsupported Media Type</h1></body></html>";
        send(client_sock, unsupported_page, strlen(unsupported_page), 0);
        return;
    }

    //if file is not found
    FILE *file = fopen(filename, "rb");
    if (!file) {
        const char *error_page = "HTTP/1.1 404 Not Found\r\n""Content-Type: text/html\r\n\r\n""<html><body><h1>404 Not Found</h1></body></html>";
        send(client_sock, error_page, strlen(error_page), 0);
        return;
    }

    //send file to client
    char header[BUF_SIZE];
    snprintf(header, sizeof(header), "HTTP/1.1 200 OK\r\n" "Content-Type: %s\r\n\r\n", mime_type);
    send(client_sock, header, strlen(header), 0);

    //dynamically allocate buffer based on file size send file to client in chunks
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char *buffer = (char *)malloc(file_size);

    fread(buffer, 1, file_size, file);
    send(client_sock, buffer, file_size, 0); 

    free(buffer);
    fclose(file);
}

//client requests for same page
// void handle_client(void *client_sock_ptr) {
//     SOCKET client_sock = *(SOCKET *)client_sock_ptr;
//     free(client_sock_ptr); 

//     char buffer[BUF_SIZE];
//     int read_size = recv(client_sock, buffer, BUF_SIZE - 1, 0);
//     if (read_size <= 0) {
//         perror("recv failed");
//         closesocket(client_sock);
//         return;
//     }

//     buffer[read_size] = '\0'; 

//     serve_file(client_sock, "www/index.html");
//     closesocket(client_sock);
// }


//client requests for different pages
void handle_client(void *client_sock_ptr) {
    SOCKET client_sock = *(SOCKET *)client_sock_ptr;
    free(client_sock_ptr);

    char buffer[BUF_SIZE];
    int read_size = recv(client_sock, buffer, BUF_SIZE - 1, 0); //receive request from client
    if (read_size <= 0) {
        perror("recv failed");
        closesocket(client_sock);
        return;
    }
    buffer[read_size] = '\0'; 

    //parsing HTTP request to get requested file path
    char method[10], path[255];
    if (sscanf(buffer, "%s %s", method, path) != 2) {
        closesocket(client_sock);
        return;
    }

    //to ignore the favicon.ico request from browser
    if (strcmp(path, "/favicon.ico") == 0) {
        closesocket(client_sock);
        return;
    }

    char timestamp[20];
    get_timestamp(timestamp, sizeof(timestamp));
    printf("[%s] HTTP Request: %s %s\n", timestamp, method, path);

    //serve default file if path is root
    if (strcmp(path, "/") == 0) {
        serve_file(client_sock, "www/index.html");
    } else {
        char filepath[512];  
        snprintf(filepath, sizeof(filepath), "www%s", path);
        serve_file(client_sock, filepath);
    }

    //closing connection
    closesocket(client_sock); 
}

//initializes the server, listens for incoming connections, and processes client requests
int main() { 
    init_winsock();

    SOCKET server_sock, client_sock;
    struct sockaddr_in server_addr, client_addr;
    int client_addr_len = sizeof(client_addr);

    //creating socket
    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == INVALID_SOCKET) {
        perror("Socket creation failed");
        cleanup_winsock();
        exit(1);
    }

    //prepare the server address struct
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(PORT);

    //Bind the socket to the available network IP address and port
    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) == SOCKET_ERROR) {
        perror("Bind failed");  //if port used by other process
        closesocket(server_sock);
        cleanup_winsock();
        exit(1);
    }

    //listening for incoming connections
    if (listen(server_sock, BACKLOG) == SOCKET_ERROR) {
        perror("Listen failed");
        closesocket(server_sock);
        cleanup_winsock();
        exit(1);
    }

    printf("Server is listening on port %d...\n", PORT);

    //accepting incoming connections and call to process request
    while (1) {
        client_sock = accept(server_sock, (struct sockaddr*)&client_addr, &client_addr_len);
        if (client_sock == INVALID_SOCKET) {
            perror("Accept failed");
            continue;
        }

        //allocate memory for client socket and create a new thread to handle the client
        SOCKET *client_sock_ptr = (SOCKET *)malloc(sizeof(SOCKET));
        *client_sock_ptr = client_sock;
        _beginthread(handle_client, 0, client_sock_ptr);
    }

    //after finishing handling connections, close server socket and clean up Winsock
    closesocket(server_sock);
    cleanup_winsock();
    return 0;
}
