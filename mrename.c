#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <sys/uio.h>

static const char *get_editor_or_vi(bool visual) {
	/* getenv isn't bad here, because:
	1. setenv is evil and shouldn't be used, not getenv.
	2. It is needed a fraction of second, we don't store it
		long enough before it gets invalidated.
	*/
	const char *editor;
	if (visual) {
		editor = getenv("VISUAL");
		if (editor != NULL) {
			return editor;
		}
	}
	editor = getenv("EDITOR");
	if (editor != NULL) {
		return editor;
	}
	return "vi";
}

static size_t parse_lines(size_t text_length, char text[text_length], char **lines[]) {
	size_t linenum = 0;
	size_t lines_cap = 64;
	*lines = malloc(sizeof **lines * lines_cap);
	if (*lines == NULL) {
		perror("malloc");
		return -1;
	}
	size_t line_start = 0;
	size_t i;
	for (i = 0; i < text_length; ++i) {
		if (text[i] == '\0') break;
		if (text[i] == '\n') {
			if (lines_cap <= linenum) {
				lines_cap *= 2;
				*lines = realloc(*lines, sizeof **lines * lines_cap);
				if (*lines == NULL) {
					perror("realloc");
					return -1;
				}
			}
			(*lines)[linenum] = strndup(text + line_start, i - line_start);
			i += 1;
			line_start = i;
			linenum += 1;
			continue;
		}
	}
	if (line_start < i - 1) {
		if (lines_cap <= linenum) {
			lines_cap += 1;
			*lines = realloc(*lines, sizeof **lines * lines_cap);
			if (*lines == NULL) {
				perror("realloc");
				return -1;
			}
		}
		(*lines)[linenum] = strndup(text + line_start, i - line_start);
		linenum += 1;
	}
	return linenum;
}

static char *read_entire_file(int fd, size_t *size) {
	size_t buffer_length = 4096;
	char *buffer = malloc(sizeof *buffer * buffer_length);
	if (buffer == NULL) {
		perror("malloc");
		return NULL;
	}
	*size = 0;
	do {
		size_t readed = read(fd, buffer + *size, buffer_length - *size);
		if (readed > 0) {
			*size += readed;
		} else if (readed == 0) {
			break;
		} else {
			perror("read");
			return NULL;
		}
		if (*size >= buffer_length) {
			buffer_length *= 2;
			buffer = realloc(buffer, buffer_length);
			if (buffer == NULL) {
				perror("malloc");
				return NULL;
			}
		}
	} while (1);
	return buffer;
}

static int propose_edit(int length, char *const names[length]) {
	pid_t pid;
	char temp_path[] = "/var/tmp/mrename_XXXXXX";
	int temp_file = mkstemp(temp_path);
	if (temp_file < 0) {
		perror("mkstemp");
		return -1;
	}
	for (int i = 0; i < length; ++i) {
		writev(temp_file, (const struct iovec[]){{names[i], strlen(names[i])}, {"\n", 1}}, 2);
	}
	pid = fork();
	if (pid == -1) {
		perror("fork");
		return -1;
	} else if (pid == 0) {
		char *editor = (char *)get_editor_or_vi(true);
		if (execvp(editor, (char *const []){editor, temp_path, NULL}) != -1) {
			perror("your system is very broken");
			exit(-228);
		}
		editor = (char *)get_editor_or_vi(false);
		if (execvp(editor, (char *const []){editor, temp_path, NULL}) != -1) {
			perror("your system is very broken");
			exit(-272);
		}
		execvp("vi", (char *const[]){"vi", temp_path, NULL});
		fprintf(stderr, "https://www.vim.org/download.php\n");
		exit(-1);
	}
	int status = 0;
	int err = waitpid(pid, &status, 0);
	if (err == -1) {
		perror("waitpid");
		close(temp_file);
		unlink(temp_path);
		return -1;
	}
	if (status != 0) {
		fprintf(stderr, "Exited with non-zero code, not changing...\n");
		close(temp_file);
		unlink(temp_path);
		return -1;
	}
	lseek(temp_file, 0, SEEK_SET);
	size_t buffer_size = 0;
	char *new_buffer = read_entire_file(temp_file, &buffer_size);
	close(temp_file);
	unlink(temp_path);
	if (new_buffer == NULL) {
		perror("read_entire_file");
		return -1;
	}
	char **new_names = NULL;
	size_t new_length = parse_lines(buffer_size, new_buffer, &new_names);
	if (new_length == -1) {
		perror("parse_lines");
		return -1;
	}
	size_t min_length = new_length < length ? new_length : length;
	for (size_t i = 0; i < min_length; ++i) {
		rename(names[i], new_names[i]);
		printf("% 4d: `%s' -> `%s'\n", i, names[i], new_names[i]);
	}
	return status;
}

int main(int argc, char *argv[argc]) {
	if (argc > 1) {
		return propose_edit(argc - 1, argv + 1);
	}
	size_t buffer_count = 0;
	char *buffer = read_entire_file(0, &buffer_count);
	char **lines;
	size_t maxline = parse_lines(buffer_count, buffer, &lines);
	free(buffer);
	if (maxline == -1) {
		perror("parse_lines");
		return -1;
	}
	return propose_edit(maxline, lines);
}
