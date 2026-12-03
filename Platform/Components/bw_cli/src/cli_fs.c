/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : cli_fs.c
Description : File system commands for the FreeRTOS CLI.
History:
***************************************************************************/

/* LittleFS CLI for the module's /data volume. */
#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"
#include "cli_app.h"
#include "nand_lfs_port.h"

#include <stdio.h>
#include <string.h>

#define FS_PATH_MAX 256u
#define DATA_MOUNT "/data"

/* cli_app_process_line serializes UART and USB command handlers. */
static char cwd[FS_PATH_MAX] = "/";
static char path[FS_PATH_MAX];
static char destination[FS_PATH_MAX];

static int build_path(const char *arg, size_t len, char *out)
{
    strcpy(out, (len && *arg == '/') ? "/" : cwd);
    while (len > 0)
    {
        const char *slash = memchr(arg, '/', len);
        size_t part = slash ? (size_t)(slash - arg) : len;
        if (part == 2 && memcmp(arg, "..", 2) == 0)
        {
            char *last = strrchr(out, '/');
            if (last == out)
            {
                ++last;
            }
            *last = '\0';
        }
        else if (part && !(part == 1 && *arg == '.'))
        {
            size_t used = strlen(out);
            size_t start = used + (used > 1);
            if (start + part >= FS_PATH_MAX)
            {
                return LFS_ERR_NAMETOOLONG;
            }
            if (used > 1)
            {
                out[used] = '/';
            }
            memcpy(out + start, arg, part);
            out[start + part] = '\0';
        }
        if (!slash)
        {
            break;
        }
        arg = slash + 1;
        len -= part + 1;
    }
    return 0;
}

static int param_path(const char *cmd, BaseType_t index, char *out)
{
    BaseType_t len;
    const char *arg = FreeRTOS_CLIGetParameter(cmd, index, &len);
    return build_path(arg, arg ? (size_t)len : 0, out);
}

/* The virtual root is handled by the directory commands. */
static int data_path(const char *absolute, const char **local)
{
    const size_t prefix = sizeof(DATA_MOUNT) - 1;
    if (strncmp(absolute, DATA_MOUNT, prefix) ||
        (absolute[prefix] != '/' && absolute[prefix] != '\0'))
    {
        cli_app_printf("Expected a path under /data\r\n");
        return LFS_ERR_INVAL;
    }
    if (!g_lfs_data_mounted)
    {
        cli_app_printf("/data is not mounted\r\n");
        return LFS_ERR_IO;
    }
    *local = absolute[prefix] ? absolute + prefix : "/";
    return 0;
}

static BaseType_t result(char *out, size_t cap, int err)
{
    if (err < 0)
    {
        snprintf(out, cap, "LittleFS error %d\r\n", err);
    }
    return pdFALSE;
}

static int list_dir(const char *absolute)
{
    if (strcmp(absolute, "/") == 0)
    {
        if (g_lfs_data_mounted)
        {
            cli_app_printf("data/\r\n");
        }
        return 0;
    }
    const char *local;
    lfs_dir_t dir;
    struct lfs_info info;
    int err = data_path(absolute, &local);
    if (err < 0)
    {
        return err;
    }
    err = lfs_dir_open(&g_lfs_data, &dir, local);
    if (err < 0)
    {
        return err;
    }
    while ((err = lfs_dir_read(&g_lfs_data, &dir, &info)) > 0)
    {
        if (info.type == LFS_TYPE_DIR)
        {
            cli_app_printf("%s/\r\n", info.name);
        }
        else
        {
            cli_app_printf("%-32s %lu\r\n", info.name, (unsigned long)info.size);
        }
    }
    int close_err = lfs_dir_close(&g_lfs_data, &dir);
    return err < 0 ? err : close_err;
}

static BaseType_t pwd_cmd(char *out, size_t cap, const char *cmd)
{
    (void)cmd;
    cli_app_printf("%s\r\n", cwd);
    return result(out, cap, list_dir(cwd));
}

static BaseType_t ls_cmd(char *out, size_t cap, const char *cmd)
{
    BaseType_t len;
    if (FreeRTOS_CLIGetParameter(cmd, 2, &len))
    {
        snprintf(out, cap, "Usage: ls [path]\r\n");
        return pdFALSE;
    }
    int err = param_path(cmd, 1, path);
    return result(out, cap, err < 0 ? err : list_dir(path));
}

static int stat_path(const char *absolute, struct lfs_info *info)
{
    const char *local;
    if (strcmp(absolute, "/") == 0)
    {
        info->type = LFS_TYPE_DIR;
        info->size = 0;
        return 0;
    }
    int err = data_path(absolute, &local);
    return err < 0 ? err : lfs_stat(&g_lfs_data, local, info);
}

static BaseType_t stat_cmd(char *out, size_t cap, const char *cmd)
{
    struct lfs_info info;
    int err = param_path(cmd, 1, path);
    if (err == 0)
    {
        err = stat_path(path, &info);
    }
    if (err == 0)
    {
        snprintf(out, cap, "%s: backend=lfs type=%s size=%lu\r\n", path,
                 info.type == LFS_TYPE_DIR ? "dir" : "file", (unsigned long)info.size);
    }
    return result(out, cap, err);
}

static BaseType_t cd_cmd(char *out, size_t cap, const char *cmd)
{
    struct lfs_info info;
    int err = param_path(cmd, 1, path);
    if (err == 0)
    {
        err = stat_path(path, &info);
    }
    if (err == 0)
    {
        if (info.type != LFS_TYPE_DIR)
        {
            return result(out, cap, LFS_ERR_NOTDIR);
        }
        strcpy(cwd, path);
    }
    return result(out, cap, err);
}

static BaseType_t df_cmd(char *out, size_t cap, const char *cmd)
{
    const char *local;
    BaseType_t len;
    if (FreeRTOS_CLIGetParameter(cmd, 2, &len))
    {
        snprintf(out, cap, "Usage: df [path]\r\n");
        return pdFALSE;
    }
    int err = param_path(cmd, 1, path);
    if (err == 0)
    {
        err = data_path(strcmp(path, "/") == 0 ? DATA_MOUNT : path, &local);
    }
    if (err < 0)
    {
        return result(out, cap, err);
    }
    lfs_ssize_t blocks = lfs_fs_size(&g_lfs_data);
    if (blocks < 0)
    {
        return result(out, cap, blocks);
    }
    size_t total = nand_lfs_partition_total_bytes(&g_lfs_data);
    size_t used = (size_t)blocks * nand_lfs_partition_block_size(&g_lfs_data);
    snprintf(out, cap, "/data: total=%lu KB used=%lu KB free=%lu KB\r\n",
             (unsigned long)(total / 1024), (unsigned long)(used / 1024),
             (unsigned long)((total > used ? total - used : 0) / 1024));
    return pdFALSE;
}

static int read_file(const char *local, int hex)
{
    unsigned char buf[128];
    lfs_file_t file;
    int err = lfs_file_open(&g_lfs_data, &file, local, LFS_O_RDONLY);
    if (err < 0)
    {
        return err;
    }
    while ((err = lfs_file_read(&g_lfs_data, &file, buf, hex ? 16 : sizeof(buf))) > 0)
    {
        if (hex)
        {
            static const char digits[] = "0123456789ABCDEF";
            char line[16 * 3 + 2];
            size_t used = 0;
            for (int i = 0; i < err; ++i)
            {
                line[used++] = digits[buf[i] >> 4];
                line[used++] = digits[buf[i] & 15];
                line[used++] = ' ';
            }
            line[used++] = '\r';
            line[used++] = '\n';
            cli_app_write(line, used);
        }
        else
        {
            cli_app_write((const char *)buf, (size_t)err);
        }
    }
    int close_err = lfs_file_close(&g_lfs_data, &file);
    if (!hex)
    {
        cli_app_printf("\r\n");
    }
    return err < 0 ? err : close_err;
}

static BaseType_t read_cmd(char *out, size_t cap, const char *cmd)
{
    const char *local;
    int err = param_path(cmd, 1, path);
    if (err == 0)
    {
        err = data_path(path, &local);
    }
    if (err == 0)
    {
        err = read_file(local, strncmp(cmd, "hexdump ", 8) == 0);
    }
    return result(out, cap, err);
}

static int write_bytes(lfs_file_t *file, const void *data, size_t len)
{
    lfs_ssize_t n = lfs_file_write(&g_lfs_data, file, data, len);
    return n < 0 ? n : ((size_t)n == len ? 0 : LFS_ERR_IO);
}

static BaseType_t echo_cmd(char *out, size_t cap, const char *cmd)
{
    const char *text = cmd + sizeof("echo") - 1;
    text += strspn(text, " ");
    if (!*text)
    {
        snprintf(out, cap, "Usage: echo <text> [> file | >> file]\r\n");
        return pdFALSE;
    }
    int quoted = 0;
    const char *end = text;
    while (*end && (*end != '>' || quoted))
    {
        if (*end == '"')
        {
            quoted = !quoted;
        }
        ++end;
    }
    size_t len = (size_t)(end - text);
    while (len && text[len - 1] == ' ')
    {
        --len;
    }
    if (len >= 2 && text[0] == '"' && text[len - 1] == '"')
    {
        ++text;
        len -= 2;
    }
    if (!*end)
    {
        cli_app_write(text, len);
        cli_app_printf("\r\n");
        return pdFALSE;
    }
    int append = end[1] == '>';
    const char *name = end + (append ? 2 : 1);
    name += strspn(name, " ");
    size_t name_len = strlen(name);
    while (name_len && name[name_len - 1] == ' ')
    {
        --name_len;
    }
    if (name_len == 0)
    {
        snprintf(out, cap, "echo: missing filename\r\n");
        return pdFALSE;
    }
    const char *local;
    int err = build_path(name, name_len, path);
    if (err == 0)
    {
        err = data_path(path, &local);
    }
    lfs_file_t file;
    if (err == 0)
    {
        err = lfs_file_open(&g_lfs_data, &file, local,
                            LFS_O_WRONLY | LFS_O_CREAT | (append ? LFS_O_APPEND : LFS_O_TRUNC));
    }
    if (err == 0)
    {
        err = write_bytes(&file, text, len);
        if (err == 0)
        {
            err = write_bytes(&file, "\n", 1);
        }
        int close_err = lfs_file_close(&g_lfs_data, &file);
        err = err < 0 ? err : close_err;
    }
    if (err == 0)
    {
        snprintf(out, cap, "%s %s\r\n", append ? "appended to" : "written to", path);
    }
    return result(out, cap, err);
}

static BaseType_t edit_dir_cmd(char *out, size_t cap, const char *cmd)
{
    const char *local;
    int err = param_path(cmd, 1, path);
    if (err == 0)
    {
        err = data_path(path, &local);
    }
    if (err == 0)
    {
        if (strcmp(local, "/") == 0)
        {
            return result(out, cap, LFS_ERR_INVAL);
        }
        int create = strncmp(cmd, "mkdir ", 6) == 0;
        err = create ? lfs_mkdir(&g_lfs_data, local) : lfs_remove(&g_lfs_data, local);
        if (err == 0)
        {
            snprintf(out, cap, "%s %s\r\n", create ? "created" : "removed", path);
        }
    }
    return result(out, cap, err);
}

static int copy_file(const char *src, const char *dst, int exclusive)
{
    lfs_file_t in, dest;
    unsigned char buf[256];
    char temporary[32];
    const char *output = dst;
    const int flags = LFS_O_WRONLY | LFS_O_CREAT | LFS_O_EXCL;
    int err = lfs_file_open(&g_lfs_data, &in, src, LFS_O_RDONLY);
    if (err < 0)
    {
        return err;
    }
    err = lfs_file_open(&g_lfs_data, &dest, dst, flags);
    if (err == LFS_ERR_EXIST && !exclusive)
    {
        /* Replace an existing file only after the copy has been committed. */
        output = temporary;
        for (unsigned i = 0; err == LFS_ERR_EXIST; ++i)
        {
            snprintf(temporary, sizeof(temporary), "/.cli-cp-%u.tmp", i);
            err = lfs_file_open(&g_lfs_data, &dest, output, flags);
        }
    }
    if (err < 0)
    {
        (void)lfs_file_close(&g_lfs_data, &in);
        return err;
    }
    lfs_ssize_t n;
    while ((n = lfs_file_read(&g_lfs_data, &in, buf, sizeof(buf))) > 0)
    {
        err = write_bytes(&dest, buf, (size_t)n);
        if (err < 0)
        {
            break;
        }
    }
    int dest_err = lfs_file_close(&g_lfs_data, &dest);
    int src_err = lfs_file_close(&g_lfs_data, &in);
    if (err == 0)
    {
        err = n < 0 ? n : dest_err;
    }
    if (err == 0)
    {
        err = src_err;
    }
    if (err == 0 && output == temporary)
    {
        err = lfs_rename(&g_lfs_data, output, dst);
    }
    if (err < 0)
    {
        (void)lfs_remove(&g_lfs_data, output);
    }
    return err;
}

static BaseType_t transfer_cmd(char *out, size_t cap, const char *cmd)
{
    const int copy = strncmp(cmd, "cp ", 3) == 0;
    BaseType_t index = 1, len;
    const char *arg = FreeRTOS_CLIGetParameter(cmd, 1, &len);
    int exclusive = 0;
    if (copy && arg && *arg == '-')
    {
        if (len != 2 || (arg[1] != 'n' && arg[1] != 'f'))
        {
            snprintf(out, cap, "Usage: cp [-n|-f] <src> <dst>\r\n");
            return pdFALSE;
        }
        exclusive = arg[1] == 'n';
        ++index;
    }
    if (!FreeRTOS_CLIGetParameter(cmd, index + 1, &len) ||
        FreeRTOS_CLIGetParameter(cmd, index + 2, &len))
    {
        snprintf(out, cap, "Expected a source and a destination\r\n");
        return pdFALSE;
    }
    const char *src, *dst;
    int err = param_path(cmd, index, path);
    if (err == 0)
    {
        err = data_path(path, &src);
    }
    if (err == 0)
    {
        err = param_path(cmd, index + 1, destination);
    }
    if (err == 0)
    {
        err = data_path(destination, &dst);
    }
    if (err < 0)
    {
        return result(out, cap, err);
    }
    if (strcmp(src, "/") == 0)
    {
        return result(out, cap, LFS_ERR_INVAL);
    }
    struct lfs_info info;
    err = lfs_stat(&g_lfs_data, dst, &info);
    if (err == 0 && info.type == LFS_TYPE_DIR)
    {
        const char *base = strrchr(path, '/');
        size_t used = strlen(destination);
        if (used + strlen(base) >= sizeof(destination))
        {
            return result(out, cap, LFS_ERR_NAMETOOLONG);
        }
        strcpy(destination + used, base);
        dst = destination + sizeof(DATA_MOUNT) - 1;
    }
    else if (err < 0 && err != LFS_ERR_NOENT)
    {
        return result(out, cap, err);
    }
    if (strcmp(src, dst) == 0)
    {
        snprintf(out, cap, "Source and destination are identical\r\n");
        return pdFALSE;
    }
    err = copy ? copy_file(src, dst, exclusive) : lfs_rename(&g_lfs_data, src, dst);
    if (err == 0)
    {
        snprintf(out, cap, "%s %s -> %s\r\n", copy ? "copied" : "moved", path, destination);
    }
    return result(out, cap, err);
}

static const CLI_Command_Definition_t commands[] =
{
    { "pwd", "pwd:\r\n Print current directory and contents\r\n", pwd_cmd, 0 },
    { "cd", "cd <path>:\r\n Change current directory\r\n", cd_cmd, 1 },
    { "ls", "ls [path]:\r\n List directory contents\r\n", ls_cmd, -1 },
    { "cat", "cat <file>:\r\n Print file contents\r\n", read_cmd, 1 },
    { "hexdump", "hexdump <file>:\r\n Hex dump a file\r\n", read_cmd, 1 },
    { "echo", "echo <text> [> file | >> file]:\r\n Print, write or append text\r\n", echo_cmd, -1 },
    { "rm", "rm <path>:\r\n Remove a file or empty directory\r\n", edit_dir_cmd, 1 },
    { "cp", "cp [-n|-f] <src> <dst>:\r\n Copy a file\r\n", transfer_cmd, -1 },
    { "mv", "mv <src> <dst>:\r\n Move or rename a file\r\n", transfer_cmd, 2 },
    { "mkdir", "mkdir <dir>:\r\n Create a directory\r\n", edit_dir_cmd, 1 },
    { "stat", "stat <path>:\r\n Show file or directory status\r\n", stat_cmd, 1 },
    { "df", "df [path]:\r\n Show LittleFS usage\r\n", df_cmd, -1 }
};

void cli_fs_register(void)
{
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i)
    {
        (void)FreeRTOS_CLIRegisterCommand(&commands[i]);
    }
}
