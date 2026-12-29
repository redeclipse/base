// Join links: redeclipse://host:port opens the game and joins that server, or hands it to the game already open
// The most recently started client registers the scheme with the desktop and listens on a per-user local endpoint,
// so a link clicked while playing goes to it instead of starting another game
#include "engine.h"

#ifndef WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/file.h>
#include <sys/stat.h>
#if defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__)
#include <sys/sysctl.h>
#endif
#endif

extern char *workingdir;

#define JOINLINK_MSGLEN 300 // longest message over the endpoint, a host and port with room to spare
#define JOINLINK_HOSTLEN 255 // longest host name DNS allows
#define JOINLINK_SENDWAIT 10000 // ms a link-started process waits for a running client, which may be loading a map
VAR(IDF_PERSIST, joinlinktakewait, 0, 2000, 60000); // how long a starting game waits for one already running to hand over join links
VAR(IDF_PERSIST, joinlinkreclaim, 100, 1000, 60000); // how often a game that isn't taking join links tries to, in case the one that was has quit
VAR(IDF_PERSIST, joinlinktimeout, 100, 2000, 60000); // how long the game gives a program that opened a join link to say what it wants

namespace joinlink
{
    struct state
    {
#ifdef WIN32
        HANDLE pipe = INVALID_HANDLE_VALUE;
        bool connected = false, answered = false, release = false;
        int since = 0, msglen = 0;
        char msg[JOINLINK_MSGLEN];
#else
        int listener = -1;
        string startedas = ""; // the path the game was started with, for where the system can't say
#ifndef __linux__
        int lock = -1;
#endif
#endif
        bool owner = false, waiting = false;
        int lastclaim = 0;
        string pendinghost;
        int pendingport = 0;
    } st;

    VAR(IDF_READONLY, joinlinkport, 0, 0, 65535);
    SVAR(IDF_READONLY, joinlinkhost, "");

    static void claim();
    static void release();

    VARF(IDF_PERSIST, joinlinks, 0, 1, 1,
    {
        if(initing) return;
        if(joinlinks) start();
        else
        {
            release();
            st.waiting = false;
        }
    });

    // Only what a host name or IPv4 address can hold, as a host ends up in commands, URLs and the guidelines prompt
    bool validhost(const char *host, int len)
    {
        if(!host) return false;
        if(len < 0) len = strlen(host);
        if(len <= 0 || len > JOINLINK_HOSTLEN) return false;
        loopi(len) if(!isalnum(uchar(host[i])) && host[i] != '.' && host[i] != '-' && host[i] != '_') return false;
        return true;
    }

    // The length of the scheme and :// that a Join link starts with, or 0 if it isn't one
    int islink(const char *s)
    {
        int len = strlen(versionuname);
        return !strncasecmp(s, versionuname, len) && !strncmp(s + len, "://", 3) ? len + 3 : 0;
    }

    // Reads a Join link into a host and port; a password from an older link is dropped, and anything after the port is ignored,
    // so later links can carry more
    bool parse(const char *link, char *host, int &port)
    {
        int prefixlen = islink(link);
        if(!prefixlen) return false;
        const char *s = link + prefixlen, *end = s + strcspn(s, "/?#");
        const char *at = (const char *)memchr(s, '@', end - s);
        if(at) s = at + 1;
        const char *colon = (const char *)memchr(s, ':', end - s), *hostend = colon ? colon : end;
        int len = hostend - s;
        if(!validhost(s, len)) return false;
        port = SERVER_PORT;
        if(colon && colon + 1 < end)
        {
            int n = 0;
            for(const char *c = colon + 1; c < end; c++)
            {
                if(!isdigit(uchar(*c))) return false;
                n = n*10 + (*c - '0');
                if(n > 65535) return false;
            }
            if(n > 0) port = n;
        }
        memcpy(host, s, len);
        host[len] = '\0';
        return true;
    }

    // Joins the server from a link, asking first when that would leave a game on a server or edits that can be undone
    void open(const char *host, int port)
    {
        if(screen)
        {
            SDL_RestoreWindow(screen);
            SDL_RaiseWindow(screen);
        }
        // a link to the server this game is already on only needs the window brought up
        if(connected(false, false) && connectport == port && !strcasecmp(connectname, host)) return;
        if(connected(false, false) || (editmode && hasedits()))
        {
            setsvar("joinlinkhost", host);
            setvar("joinlinkport", port);
            triggereventcallbacks(CMD_EVENT_GAME_JOINLINK);
            return;
        }
        connectserv(host, port, NULL);
    }

    // A link that arrives before the game has loaded waits to be opened once it has
    void queue(const char *host, int port)
    {
        if(!engineready)
        {
            copystring(st.pendinghost, host);
            st.pendingport = port;
            return;
        }
        open(host, port);
    }

    static bool handle(const char *msg)
    {
        if(!strcmp(msg, "takeover"))
        {
            conoutf(colourgrey, "Join links now go to a newer copy of the game");
            st.waiting = true;
            return true;
        }
        if(strncmp(msg, "join ", 5)) return false;
        string host;
        int port = 0;
        if(sscanf(msg + 5, "%255s %d", host, &port) < 2) return false;
        defformatstring(link, "%s://%s:%d", versionuname, host, port);
        string phost;
        int pport;
        if(!parse(link, phost, pport)) return false;
        queue(phost, pport);
        return true;
    }

#ifdef WIN32
    static void endpointname(string &name)
    {
        char user[256];
        DWORD len = sizeof(user);
        if(!GetUserNameA(user, &len)) copystring(user, "user");
        for(char *c = user; *c; c++) if(!isalnum(uchar(*c))) *c = '_';
        formatstring(name, "\\\\.\\pipe\\%s-joinlink-%s", versionuname, user);
    }

    // the user a process runs as, as a SID in buf
    static bool processuser(HANDLE process, vector<uchar> &buf)
    {
        HANDLE token = NULL;
        if(!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
        DWORD len = 0;
        GetTokenInformation(token, TokenUser, NULL, 0, &len);
        bool ok = false;
        if(len)
        {
            buf.growbuf(len);
            ok = GetTokenInformation(token, TokenUser, buf.getbuf(), len, &len) != 0;
        }
        CloseHandle(token);
        return ok;
    }

    // a pipe's name can be taken by anyone, so a link only goes to a client running as the same user
    static bool sameuserpipe(HANDLE h)
    {
        ULONG pid = 0;
        if(!GetNamedPipeServerProcessId(h, &pid)) return false;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if(!process) return false;
        vector<uchar> theirs, ours;
        bool ok = processuser(process, theirs) && processuser(GetCurrentProcess(), ours) &&
            EqualSid(((TOKEN_USER *)theirs.getbuf())->User.Sid, ((TOKEN_USER *)ours.getbuf())->User.Sid);
        CloseHandle(process);
        return ok;
    }

    // Sends one message to the client holding the endpoint and waits for it to say it took it
    static bool send(const char *msg, int timeout)
    {
        string name;
        endpointname(name);
        // identification only, so whoever holds the pipe can't act as us
        DWORD flags = SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION;
        HANDLE h = CreateFileA(name, GENERIC_READ|GENERIC_WRITE, 0, NULL, OPEN_EXISTING, flags, NULL);
        if(h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeA(name, joinlinktimeout))
            h = CreateFileA(name, GENERIC_READ|GENERIC_WRITE, 0, NULL, OPEN_EXISTING, flags, NULL);
        if(h == INVALID_HANDLE_VALUE) return false;
        if(!sameuserpipe(h))
        {
            CloseHandle(h);
            conoutf(colourred, "Another user holds the endpoint for %s links, not sending them this one", versionuname);
            return false;
        }
        defformatstring(line, "%s\n", msg);
        DWORD wrote = 0;
        bool ok = false;
        if(WriteFile(h, line, strlen(line), &wrote, NULL) && wrote == strlen(line))
        {
            for(DWORD start = GetTickCount(); int(GetTickCount() - start) < timeout; )
            {
                DWORD avail = 0;
                if(!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL)) break;
                if(avail)
                {
                    char reply[8] = "";
                    DWORD got = 0;
                    ok = ReadFile(h, reply, sizeof(reply)-1, &got, NULL) && got >= 2 && !strncmp(reply, "ok", 2);
                    break;
                }
                Sleep(10);
            }
        }
        CloseHandle(h);
        return ok;
    }

    static bool bind()
    {
        string name;
        endpointname(name);
        st.pipe = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS, 1, JOINLINK_MSGLEN, JOINLINK_MSGLEN, 0, NULL);
        if(st.pipe == INVALID_HANDLE_VALUE) return false;
        st.connected = st.answered = st.release = false;
        st.msglen = 0;
        return true;
    }

    static void unbind()
    {
        if(st.pipe != INVALID_HANDLE_VALUE) CloseHandle(st.pipe);
        st.pipe = INVALID_HANDLE_VALUE;
        st.connected = st.answered = st.release = false;
        st.msglen = 0;
    }

    static void reset()
    {
        DisconnectNamedPipe(st.pipe);
        st.connected = st.answered = false;
        st.msglen = 0;
        if(st.release)
        {
            unbind();
            st.owner = false;
        }
    }

    // The pipe is in no-wait mode, so each frame looks for a connection, then its message, then for it to close
    static void poll()
    {
        if(st.pipe == INVALID_HANDLE_VALUE) return;
        if(!st.connected)
        {
            if(ConnectNamedPipe(st.pipe, NULL) || GetLastError() == ERROR_PIPE_CONNECTED)
            {
                st.connected = true;
                st.since = totalmillis;
            }
            else if(GetLastError() == ERROR_NO_DATA) DisconnectNamedPipe(st.pipe);
            return;
        }
        if(st.answered)
        {
            // the reply stays readable until the other end closes, so the pipe is only let go of then
            DWORD avail = 0;
            if(!PeekNamedPipe(st.pipe, NULL, 0, NULL, &avail, NULL) || totalmillis - st.since > joinlinktimeout) reset();
            return;
        }
        DWORD got = 0;
        if(ReadFile(st.pipe, st.msg + st.msglen, sizeof(st.msg) - 1 - st.msglen, &got, NULL) && got)
        {
            st.msglen += got;
            st.msg[st.msglen] = '\0';
            char *nl = strchr(st.msg, '\n');
            if(nl || st.msglen >= int(sizeof(st.msg)) - 1)
            {
                if(nl) *nl = '\0';
                bool ok = handle(st.msg);
                if(ok)
                {
                    DWORD wrote = 0;
                    WriteFile(st.pipe, "ok\n", 3, &wrote, NULL);
                    if(st.waiting) st.release = true;
                }
                st.answered = true;
                st.since = totalmillis;
                if(!ok) reset();
            }
        }
        else if(GetLastError() == ERROR_BROKEN_PIPE || totalmillis - st.since > joinlinktimeout) reset();
    }

    static bool writekey(HKEY root, const char *path, const char *name, const char *value)
    {
        HKEY key;
        if(RegCreateKeyExA(root, path, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) return false;
        bool ok = RegSetValueExA(key, name, 0, REG_SZ, (const BYTE *)value, strlen(value) + 1) == ERROR_SUCCESS;
        RegCloseKey(key);
        return ok;
    }

    // Points the per-user redeclipse scheme at this copy of the game, which needs no administrator rights
    static void registerscheme()
    {
        char exe[MAX_PATH];
        DWORD len = GetModuleFileNameA(NULL, exe, sizeof(exe));
        if(!len || len >= sizeof(exe)) return;
        string home;
        copystring(home, homedir);
        size_t hlen = strlen(home);
        if(hlen > 1 && (home[hlen-1] == '\\' || home[hlen-1] == '/')) home[hlen-1] = '\0'; // a trailing backslash would escape the quote
        defformatstring(base, "Software\\Classes\\%s", versionuname);
        defformatstring(iconkey, "%s\\DefaultIcon", base);
        defformatstring(commandkey, "%s\\shell\\open\\command", base);
        defformatstring(icon, "\"%s\",0", exe);
        defformatstring(command, "\"%s\" \"-h%s\" \"%%1\"", exe, home);
        defformatstring(desc, "URL:%s", versionname);
        if(!writekey(HKEY_CURRENT_USER, base, NULL, desc) || !writekey(HKEY_CURRENT_USER, base, "URL Protocol", "") ||
           !writekey(HKEY_CURRENT_USER, iconkey, NULL, icon) || !writekey(HKEY_CURRENT_USER, commandkey, NULL, command))
            conoutf(colouryellow, "Warning: could not register %s:// links", versionuname);
    }
#else
#ifndef __linux__
    // Only Linux has abstract sockets, so elsewhere the endpoint is a socket file in a folder only this user can access
    static bool privatedir(const char *dir)
    {
        mkdir(dir, 0700);
        struct stat info;
        return !lstat(dir, &info) && S_ISDIR(info.st_mode) && info.st_uid == getuid() && !(info.st_mode&(S_IRWXG|S_IRWXO)) && !access(dir, W_OK|X_OK);
    }

    static bool endpointdir(string &dir)
    {
        string base = "";
#ifdef __APPLE__
        size_t len = confstr(_CS_DARWIN_USER_CACHE_DIR, base, sizeof(base));
        if(len > sizeof(base)) base[0] = '\0';
#else
        const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
        if(cache && *cache == '/') copystring(base, cache); // a relative one is to be ignored, and would move as the game changes folder
        else if(home && *home) formatstring(base, "%s/.cache", home);
        if(base[0]) mkdir(base, 0700);
#endif
        formatstring(dir, "%s/%s-joinlink", base, versionuname);
        // a socket's path has to be short, about 100 characters, so for a longer one, or a folder that can't be used, it goes in the shared
        // temporary folder
        if(base[0] && strlen(dir) + strlen("/socket") < sizeof(sockaddr_un::sun_path) && privatedir(dir)) return true;
        formatstring(dir, "/tmp/%s-joinlink-%u", versionuname, uint(getuid()));
        return privatedir(dir);
    }

    static socklen_t endpointname(sockaddr_un &addr)
    {
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        string dir;
        if(!endpointdir(dir)) return 0;
        int len = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/socket", dir);
        if(len < 0 || len >= int(sizeof(addr.sun_path))) return 0;
        return socklen_t(offsetof(sockaddr_un, sun_path) + len + 1);
    }

    static bool setflags(int fd, bool nonblock)
    {
        int flags = fcntl(fd, F_GETFL);
#ifdef __APPLE__
        int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
        return flags >= 0 && fcntl(fd, F_SETFL, nonblock ? flags|O_NONBLOCK : flags&~O_NONBLOCK) >= 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) >= 0;
    }

    static int opensocket(bool nonblock)
    {
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if(fd >= 0 && !setflags(fd, nonblock))
        {
            close(fd);
            return -1;
        }
        return fd;
    }

    static int acceptsocket(int listener)
    {
        int fd = accept(listener, NULL, NULL);
        if(fd >= 0 && !setflags(fd, false)) // it starts with the listener's flags
        {
            close(fd);
            return -1;
        }
        return fd;
    }

    static bool sameuser(int fd)
    {
        uid_t uid;
        gid_t gid;
        return !getpeereid(fd, &uid, &gid) && uid == getuid();
    }

    static void unlockendpoint()
    {
        if(st.lock >= 0) close(st.lock);
        st.lock = -1;
    }

    // The owner holds a lock that goes away with its process, so with the lock taken, a socket file still there is from a crash
    static bool lockendpoint(const sockaddr_un &addr)
    {
        string dir;
        if(!endpointdir(dir)) return false;
        defformatstring(path, "%s/lock", dir);
        st.lock = ::open(path, O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW, 0600);
        if(st.lock < 0) return false;
        if(flock(st.lock, LOCK_EX|LOCK_NB) || (unlink(addr.sun_path) && errno != ENOENT))
        {
            unlockendpoint();
            return false;
        }
        return true;
    }
#else
    static socklen_t endpointname(sockaddr_un &addr)
    {
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        // an abstract socket, so nothing is left on disk and it goes away with the process
        int len = snprintf(addr.sun_path + 1, sizeof(addr.sun_path) - 1, "%s-joinlink-%u", versionuname, uint(getuid()));
        return socklen_t(offsetof(sockaddr_un, sun_path) + 1 + len);
    }

    static int opensocket(bool nonblock)
    {
        return socket(AF_UNIX, SOCK_STREAM|SOCK_CLOEXEC|(nonblock ? SOCK_NONBLOCK : 0), 0);
    }

    static int acceptsocket(int listener)
    {
        return accept4(listener, NULL, NULL, SOCK_CLOEXEC);
    }

    // abstract sockets have no file permissions, so anyone could take the name first or connect to it
    static bool sameuser(int fd)
    {
        ucred cred;
        socklen_t credlen = sizeof(cred);
        return !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &credlen) && cred.uid == getuid();
    }
#endif

    // The other end may have stopped waiting, which mustn't raise SIGPIPE, as that ends the game
    static bool sendbytes(int fd, const char *buf, size_t len)
    {
#ifdef __APPLE__
        return write(fd, buf, len) == ssize_t(len); // SO_NOSIGPIPE is set on the socket
#else
        return ::send(fd, buf, len, MSG_NOSIGNAL) == ssize_t(len);
#endif
    }

    static bool send(const char *msg, int timeout)
    {
        sockaddr_un addr;
        socklen_t addrlen = endpointname(addr);
        if(!addrlen) return false;
        int fd = opensocket(false);
        if(fd < 0) return false;
        bool ok = false, connected = !connect(fd, (sockaddr *)&addr, addrlen);
        if(connected && !sameuser(fd))
        {
            conoutf(colourred, "Another user holds the endpoint for %s links, not sending them this one", versionuname);
            connected = false;
        }
        if(connected)
        {
            defformatstring(line, "%s\n", msg);
            if(sendbytes(fd, line, strlen(line)))
            {
                pollfd p = { fd, POLLIN, 0 };
                if(::poll(&p, 1, timeout) > 0)
                {
                    char reply[8] = "";
                    ok = read(fd, reply, sizeof(reply)-1) >= 2 && !strncmp(reply, "ok", 2);
                }
            }
        }
        close(fd);
        return ok;
    }

    static bool bind()
    {
        sockaddr_un addr;
        socklen_t addrlen = endpointname(addr);
        if(!addrlen) return false;
#ifndef __linux__
        if(!lockendpoint(addr)) return false;
#endif
        int fd = opensocket(true);
        if(fd >= 0 && !::bind(fd, (sockaddr *)&addr, addrlen) && !listen(fd, 4))
        {
            st.listener = fd;
            return true;
        }
        if(fd >= 0) close(fd);
#ifndef __linux__
        unlockendpoint();
#endif
        return false;
    }

    static void unbind()
    {
        if(st.listener >= 0) close(st.listener);
        st.listener = -1;
#ifndef __linux__
        unlockendpoint(); // the socket file stays, and whoever takes the lock next replaces it
#endif
    }

    static void poll()
    {
        if(st.listener < 0) return;
        for(;;)
        {
            int fd = acceptsocket(st.listener);
            if(fd < 0) break;
            if(sameuser(fd))
            {
                char msg[JOINLINK_MSGLEN];
                int len = 0;
                pollfd p = { fd, POLLIN, 0 };
                while(len < int(sizeof(msg)) - 1 && ::poll(&p, 1, joinlinktimeout / 10) > 0)
                {
                    ssize_t got = read(fd, msg + len, sizeof(msg) - 1 - len);
                    if(got <= 0) break;
                    len += got;
                    msg[len] = '\0';
                    if(strchr(msg, '\n')) break;
                }
                msg[len] = '\0';
                char *nl = strchr(msg, '\n');
                if(nl) *nl = '\0';
                // a sender that stopped waiting has started a game of its own for the link, so joining too would put both on the server
                bool gone = ::poll(&p, 1, 0) > 0 && p.revents&POLLHUP;
                if((!gone || strncmp(msg, "join ", 5)) && handle(msg))
                {
                    sendbytes(fd, "ok\n", 3);
                    if(st.waiting)
                    {
                        close(fd);
                        unbind();
                        st.owner = false;
                        return;
                    }
                }
            }
            close(fd);
        }
    }

#ifdef __APPLE__
    // The app bundle's Info.plist registers the scheme, and a clicked link comes to the game as an SDL_DROPFILE event
    static void registerscheme() {}
#else
    // Escapes an argument for a desktop entry's Exec key: quoted for the command line, then backslashes doubled for the file
    static void execarg(vector<char> &buf, const char *arg)
    {
        buf.add('"');
        for(const char *c = arg; *c; c++)
        {
            if(*c == '"' || *c == '`' || *c == '$') { buf.add('\\'); buf.add('\\'); }
            else if(*c == '\\') { buf.add('\\'); buf.add('\\'); buf.add('\\'); }
            if(*c == '%') buf.add('%');
            buf.add(*c);
        }
        buf.add('"');
    }

    static void spawn(const char *cmd, const char *a, const char *b, const char *c)
    {
        pid_t pid = fork();
        if(!pid)
        {
            if(!fork())
            {
                int devnull = ::open("/dev/null", O_RDWR);
                if(devnull >= 0) { dup2(devnull, 1); dup2(devnull, 2); }
                execlp(cmd, cmd, a, b, c, (char *)NULL);
                _exit(1);
            }
            _exit(0);
        }
        else if(pid > 0) waitpid(pid, NULL, 0);
    }

    // Where this copy's binary is, which not every system can say
    static bool exepath(string &exe)
    {
#if defined(__FreeBSD__) || defined(__DragonFly__) || defined(__NetBSD__)
#ifdef __NetBSD__
        int mib[4] = { CTL_KERN, KERN_PROC_ARGS, -1, KERN_PROC_PATHNAME };
#else
        int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1 };
#endif
        size_t len = sizeof(exe);
        if(!sysctl(mib, 4, exe, &len, NULL, 0) && len > 1) return true;
#else
        ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if(len > 0)
        {
            exe[len] = '\0';
            return true;
        }
#endif
        copystring(exe, st.startedas); // OpenBSD has neither
        return exe[0] && !access(exe, X_OK);
    }

    // Writes a hidden desktop entry for this copy of the game and makes it the handler for the scheme
    static void registerscheme()
    {
        string dir;
        const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
        if(data && *data) copystring(dir, data);
        else if(home && *home) formatstring(dir, "%s/.local/share", home);
        else return;
        concatstring(dir, "/applications");
        for(char *c = dir + 1; *c; c++) if(*c == '/') { *c = '\0'; mkdir(dir, 0755); *c = '/'; }
        mkdir(dir, 0755);
        if(access(dir, W_OK)) return;

        string exe = "", script, cwd = "";
        if(!getcwd(cwd, sizeof(cwd))) return;
        string hdir;
        if(homedir[0] == '/') copystring(hdir, homedir);
        else formatstring(hdir, "%s/%s", cwd, homedir);
        size_t hlen = strlen(hdir);
        if(hlen > 1 && hdir[hlen-1] == '/') hdir[hlen-1] = '\0';
        defformatstring(homearg, "-h%s", hdir);

        vector<char> exec;
        // a portable copy goes through its script, which finds its libraries; a system install's binary uses the system's
        formatstring(script, "%s/%s.sh", cwd, versionuname);
        if(!access(script, X_OK)) execarg(exec, script);
        else if(exepath(exe)) execarg(exec, exe);
        else return;
        exec.add(' ');
        execarg(exec, homearg);
        exec.put(" %u", 3);
        exec.add('\0');

        defformatstring(path, "%s/%s-url.desktop", dir, versionuname);
        defformatstring(entry, "[Desktop Entry]\nType=Application\nName=%s\nNoDisplay=true\nMimeType=x-scheme-handler/%s;\nPath=%s\nExec=%s\n",
            versionname, versionuname, cwd, exec.getbuf());

        // only a change needs the desktop told again, so starting the same copy twice costs nothing
        FILE *f = fopen(path, "r");
        if(f)
        {
            char old[sizeof(entry)];
            size_t got = fread(old, 1, sizeof(old) - 1, f);
            old[got] = '\0';
            fclose(f);
            if(!strcmp(old, entry)) return;
        }
        f = fopen(path, "w");
        if(!f) return;
        bool ok = fputs(entry, f) >= 0;
        if(fclose(f) || !ok) return;
        defformatstring(desktop, "%s-url.desktop", versionuname);
        defformatstring(mime, "x-scheme-handler/%s", versionuname);
        spawn("xdg-mime", "default", desktop, mime);
    }
#endif
#endif

    static void release()
    {
        unbind();
        st.owner = false;
    }

    static void claim()
    {
        st.lastclaim = totalmillis;
        if(!bind()) return;
        st.owner = true;
        st.waiting = false;
        registerscheme();
    }

    // Takes the endpoint from the client holding it, if any, and registers this copy as the scheme's handler
    void start()
    {
        if(!joinlinks || st.owner) return;
        if(bind())
        {
            st.owner = true;
            st.waiting = false;
            registerscheme();
            return;
        }
        // the owner lets go once it has replied, so the endpoint frees up shortly after
        if(send("takeover", joinlinktakewait)) for(int start = SDL_GetTicks(); int(SDL_GetTicks() - start) < joinlinktakewait; )
        {
            if(bind())
            {
                st.owner = true;
                st.waiting = false;
                registerscheme();
                return;
            }
            SDL_Delay(20);
        }
#if !defined(WIN32) && !defined(__linux__)
        string dir;
        if(!endpointdir(dir)) conoutf(colouryellow, "Warning: neither your cache folder nor %s can be used, so this copy can't take %s links", dir, versionuname);
#endif
        st.waiting = true;
        st.lastclaim = totalmillis;
    }

    // Called before the game changes folder, as the path it was started with can be relative to the one it began in
    void init(const char *bin)
    {
#ifndef WIN32
        char *full = bin && strchr(bin, '/') ? realpath(bin, NULL) : NULL;
        if(full && strlen(full) < sizeof(st.startedas)) copystring(st.startedas, full);
        free(full);
#endif
    }

    // Hands a link to the running client, returning true when it took it
    bool handoff(const char *host, int port)
    {
        defformatstring(msg, "join %s %d", host, port);
        return send(msg, JOINLINK_SENDWAIT);
    }

    void update()
    {
        if(st.pendingport && engineready)
        {
            int port = st.pendingport;
            st.pendingport = 0;
            open(st.pendinghost, port);
        }
        if(!joinlinks) return;
        if(st.owner) poll();
        else if(st.waiting && totalmillis - st.lastclaim >= joinlinkreclaim) claim();
    }

    // A Steam build started outside Steam would be started again by Steam without its arguments, so the link goes
    // through Steam instead
    bool steamlaunch()
    {
        if(!st.pendingport) return false;
        const char *host = st.pendinghost;
        int port = st.pendingport;
        if(!versionsteamid || strncmp(versionbranch, "steam", 5) || getenv("SteamGameId") || getenv("SteamAppId")) return false;
        defformatstring(url, "steam://run/%d//%s%%3A%%2F%%2F%s%%3A%d", versionsteamid, versionuname, host, port);
        concatstring(url, "/");
#if SDL_VERSION_ATLEAST(2, 0, 14)
        return SDL_OpenURL(url) == 0;
#elif !defined(WIN32) && !defined(__APPLE__)
        spawn("xdg-open", url, NULL, NULL);
        return true;
#else
        return false;
#endif
    }
}

ICOMMAND(0, joinlinkopen, "", (), { connectserv(joinlink::joinlinkhost, joinlink::joinlinkport, NULL); });
