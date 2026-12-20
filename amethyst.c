/*
 * I, I wish you could swim
 * Like dolphins, dolphins can swim
 * Though nothing, nothing will keep us together
 * We can beat them forever and ever
 */

/*** Importing libraries ***/
#define _DEFAULT_SOURCE
#define _BSD_SOURCE
#define _GNU_SOURCE
// following header files use the above macros to decide what feature to use
#include <unistd.h>
#include <termios.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <ctype.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>

/*** Definitions ***/
#define CTRL_KEY(k) ((k) & 0x1f)
#define BUFF_INIT {NULL, 0}
#define AMETHYST_VER " fuck no"
#define AMETHYST_TAB_STOP 8

enum editorKey {	
	ARROW_LEFT = 1000,
	ARROW_RIGHT,
	ARROW_UP,
	ARROW_DOWN,
	PAGE_UP,
	PAGE_DOWN,
	HOME_KEY,
	END_KEY,
	DEL_KEY
};

/*** Data ***/
typedef struct erow {
	int size;
	int rsize;
	char *chars;
	char *render;
} erow;

//original flags data
struct editorConfig {
	int cx, cy;
	int rx;
	int rowOff;
	int colOff;
	int screenrows;
	int screencols;
	int numrows;
	erow *row;
	struct termios orig_termios;
};

struct editorConfig E;

/*** Terminal ***/
void die(const char *s) {
	write(STDOUT_FILENO, "\x1b[2J", 4);
	write(STDOUT_FILENO, "\x1b[H", 3);
	perror(s);
	exit(1);
}

void disableRawMode () {
	if(tcsetattr(STDIN_FILENO, TCSAFLUSH, &E.orig_termios) == -1) die("Set Attribute Failed While Disabling Raw Mode");
}

void enableRawMode () {
	if (tcgetattr(STDIN_FILENO, &E.orig_termios) == -1) die("Failed to get original attributes while enabling raw mode");
	atexit(disableRawMode);

	struct termios raw = E.orig_termios;

	/*
	--- INPUT FLAGS ---
	BRKINT -> Break condition similar to SIGINT (Ctrl + C)
	INPCK -> Enables parity checking, not for modern terminal ecosystems
	ISTRIP -> Strips (Resets) the 8th bit of each input byte to be stripped (Prolly already off)
	IXON -> Software Flow Control Flags (Ctrl + S / Q)
	*/
	raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
	
	/*
	--- OUTPUT FLAGS ---
	OPOST -> Transates "\n" to "\r\n" (Added \r\n to printf in order to see effects)
	*/
	raw.c_oflag &= ~(OPOST);
	
	/*
	--- CONTROL FLAGS ---
	CS8 -> Not a flag, a bit mask with multiple bits : sets character size to 8 bits (default in most cases)
	*/
	raw.c_cflag |= (CS8);
	
	/*
	--- LOCAL FLAGS ---
	ECHO -> Showing what you're typing on the terminal (Raw Mode)
	IEXTEN -> Ctrl + V/O 
	ICANON -> Canonical/ cooking mode
	ISIG -> Signal flags (Termination/ Suspension)
	*/
	raw.c_lflag &= ~(ECHO | IEXTEN | ICANON | ISIG);
	
	// VMIN -> Control Character for minimum number of bytes of input needed before read()
	raw.c_cc[VMIN] = 0;
	
	// VTIME -> Control Character for maximum amount of wait time before read() returns 
	raw.c_cc[VTIME] = 1;
	
	if(tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) die("Failed to set attributes while enablind raw mode");
}

int editorReadKey () {
	int nread; // holds the {-1, 0, 1} value from read and checks error condition only if it's not 1
	char c;
	while ((nread = read(STDIN_FILENO, &c, 1)) != 1) {
		if (nread == -1 && errno != EAGAIN) die("Failed to read");
	}

	if (c == '\x1b') {
		char seq[3];

		if (read(STDIN_FILENO, &seq[0], 1) != 1) return '\x1b';
		if (read(STDIN_FILENO, &seq[1], 1) != 1) return '\x1b';

		if (seq[0] == '[') {
			if (seq[1] >= '0' && seq[1] <= '9') {
				if (read(STDIN_FILENO, &seq[2], 1) != 1) return '\x1b';
				if (seq[2] == '~') {
					switch (seq[1]) {
						case '1' : return HOME_KEY;
						case '3' : return DEL_KEY;
						case '4' : return END_KEY;
						case '5' : return PAGE_UP;
						case '6' : return PAGE_DOWN;
						case '7' : return HOME_KEY;
						case '8' : return END_KEY;
					}
				}
			} else {
				switch (seq[1]) {
					case 'A' : return ARROW_UP;
					case 'B' : return ARROW_DOWN;
					case 'C' : return ARROW_RIGHT;
					case 'D' : return ARROW_LEFT;
					case 'H': return HOME_KEY;
                    case 'F': return END_KEY;
				}
			}
		} else if (seq[0] == 'O') {
			switch (seq[1]) {
				case 'H' : return HOME_KEY;
				case 'F' : return END_KEY;
			}
		}

		return '\x1b';
	} else {
		return c;
	}
}

int getWindowSize (int *rows, int *cols) {
	struct winsize ws;

	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
		return -1;
	} else {
		*cols = ws.ws_col;
		*rows = ws.ws_row;
		return 0;
	}
}

/*** Row Operations ***/

int editorRowCxToRx (erow *row, int cx) {
	int rx = 0;
	int j = 0;
	for (j = 0; j < cx; j++) {
		if (row->chars[j] == '\t') {
			rx += (AMETHYST_TAB_STOP - 1) - (rx % AMETHYST_TAB_STOP);
			rx++;
		}
	} return rx;
}

void editorUpdateRow(erow *row) {
	int tabs = 0;
	int j;

	for (j = 0; j < row->size; j++) {
		if (row->chars[j] == '\t') tabs++;
	}
	free(row->render);
	row->render = malloc(row->size + tabs * (AMETHYST_TAB_STOP - 1) + 1);

	int idx = 0;
	for (j = 0; j < row->size; j++) {
		if (row->chars[j] == '\t') {
			row->render[idx++] = ' ';
			while (idx % AMETHYST_TAB_STOP != 0) row->render[idx++] = ' ';
		} else {
			row->render[idx++] = row->chars[j];
		}
	}
	row->render[idx] = '\0';
	row->rsize = idx;
}

void editorAppendRow(char *s, size_t len) {
	E.row = realloc(E.row, sizeof(erow) * (E.numrows + 1));
	
	int at = E.numrows;
	E.row[at].size = len;
	E.row[at].chars = malloc(len + 1);
	memcpy(E.row[at].chars, s, len);
	E.row[at].chars[len] = '\0';

	E.row[at].rsize = 0;
	E.row[at].render = NULL;
	editorUpdateRow(&E.row[at]);

	E.numrows++;
}

/*** File I/O ***/
void editorOpen (char *filename) {
	//char *line = "Hello World!";
	//ssize_t linelen = 12;
	FILE *fp = fopen(filename, "r");
	if (!fp) die("Failed to Open File");

	char *line = NULL;
	size_t linecap = 0;
	ssize_t linelen;
	// linelen = getline(&line, &linecap, fp);
	// if (linelen != -1) {
	while ((linelen = getline(&line, &linecap, fp)) != -1) {
		while (linelen > 0 && (line[linelen - 1] == '\n' || line[linelen - 1] == '\r'))
			linelen--;

		editorAppendRow(line, linelen);

	}
	free(line);
	fclose(fp);
}

/*** Appending Buffer for Write ***/
struct Buffer {
	char *b;
	int len;
};

//Buffer Append func
void bufferAppend (struct Buffer *buffer, const char *s, int len) {
	char* new = realloc (buffer->b, buffer->len + len);
	
	if (new == NULL) return;
	memcpy (&new[buffer->len], s, len);
	buffer->b = new;
	buffer->len += len;
}	

//Buffer Destructor
void bufferFree (struct Buffer *buffer) {
	free(buffer->b);
}

/*** Output ***/

void editorScroll () {
	E.rx = E.cx;
	if (E.cy < E.numrows) {
		E.rx = editorRowCxToRx(&E.row[E.cy], E.cx);
	}

	if (E.cy < E.rowOff) {
		E.rowOff = E.cy;
	} 
	if (E.cy >= E.rowOff + E.screenrows) {
		E.rowOff = E.cy - E.screenrows + 1;
	}
	if (E.rx < E.colOff) {
		E.colOff = E.rx;
	}
	if (E.rx >= E.colOff + E.screencols) {
		E.colOff = E.rx - E.screencols + 1;
	}
}


void editorDrawRows(struct Buffer *buffer) {
	int y;

	for (y = 0; y < E.screenrows; y++) {
		int filerow = y + E.rowOff;

		if (filerow >= E.numrows) {
			if (E.numrows == 0 && y == E.screenrows / 5) {
				char welcome[80];
				int welcome_len = snprintf(welcome, sizeof(welcome), 
						"\e[1;3;38;2;153;102;204mAmethyst Editor\e[0m --ver%s", AMETHYST_VER);
				if (welcome_len > E.screencols) welcome_len = E.screencols;
				
				int padding = (E.screencols - welcome_len) / 2;
				if (padding) {
					bufferAppend(buffer, ">", 1);
					padding--;
				} while (padding--) bufferAppend(buffer, " ", 1);

				bufferAppend (buffer, welcome, welcome_len);
			} else {		
				bufferAppend (buffer, ">", 1);
			}
		} else {
		
			// int len = E.row.size;
			// if (len > E.screencols) len = E.screencols;
			int len = E.row[filerow].rsize - E.colOff;
			if (len < 0) len = 0;
			if (len > E.screencols) len = E.screencols;
			bufferAppend (buffer, &E.row[filerow].render[E.colOff], len);
		}


		bufferAppend (buffer, "\x1b[K", 3);
		//write(STDOUT_FILENO, "~", 1);
		if (y < E.screenrows - 1) bufferAppend (buffer, "\r\n", 2); //write(STDOUT_FILENO, "\r\n", 2);
	}
}

void editorRefreshScreen () {
	editorScroll();

	struct Buffer buff = BUFF_INIT;
	
	bufferAppend(&buff, "\x1b[?25l", 6);	
	bufferAppend(&buff, "\x1b[H", 3);

	editorDrawRows(&buff);
	
	char buf[32];
	snprintf(buf,
		sizeof(buf),
		"\x1b[%d;%dH",
		(E.cy - E.rowOff) + 1,
		(E.rx - E.colOff) + 1
		);
	bufferAppend(&buff, buf, strlen(buf));	

	bufferAppend(&buff, "\x1b[?25h", 6);

	write(STDOUT_FILENO, buff.b, buff.len);
	bufferFree(&buff);
}

/*** Input ***/

void editorMoveCursor (int key) {
	erow *row = (E.cy >= E.numrows) ? NULL : &E.row[E.cy];

	switch (key) {
		case ARROW_LEFT:
			if (E.cx != 0) {
				E.cx--;
			} else if (E.cy > 0) {
				E.cy--;
				E.cx = E.row[E.cy].size;
			}
			break;
		case ARROW_RIGHT:
			if (row && E.cx < row->size) {
				E.cx++;
			} else if (row && E.cx == row->size) {
				E.cy++;
				E.cx = 0;
			}
			break;
		case ARROW_UP:
			if (E.cy != 0) {
				E.cy--;
			}
			break;
		case ARROW_DOWN:
			if (E.cy < E.numrows) {
				E.cy++;
			}
			break;
	}

	row = (E.cy >= E.numrows) ? NULL : &E.row[E.cy];
	int rowLen = row ? row->size : 0;
	if (E.cx > rowLen) E.cx = rowLen;
}

void editorProcessKeypress () {
	int c = editorReadKey();
	switch (c) {
		case CTRL_KEY('q') :
			write(STDOUT_FILENO, "\x1b[2J", 4);
			write(STDOUT_FILENO, "\x1b[H", 3);
			exit (0);
			break;

		case PAGE_UP :
		case PAGE_DOWN :
		{
			if (c == PAGE_UP) {
				E.cy = E.rowOff;
			} else if (c == PAGE_DOWN) {
				E.cy = E.rowOff + E.screenrows - 1;
				if (E.cy > E.numrows) E.cy = E.numrows;
			}

			int times = E.screenrows;
			while (times--) {
				editorMoveCursor(c == PAGE_UP ? ARROW_UP : ARROW_DOWN);
			}
		} break;

		case HOME_KEY:
			E.cx = 0;
			break;
		case END_KEY:
			E.cx = E.screencols - 1;
			break;

		case ARROW_UP:
		case ARROW_DOWN:
		case ARROW_LEFT:
		case ARROW_RIGHT:
			editorMoveCursor(c);
			break;
	}
}

/*** init ***/
void initEditor () {
	
	E.cx = 0;
	E.cy = 0;
	E.rx = 0;
	E.rowOff = 0;
	E.colOff = 0;
	E.numrows = 0;
	E.row = NULL;
	
	if (getWindowSize(&E.screenrows, &E.screencols) == -1) die("Windows Size get failed");
}

int main (int argc, char *argv[]) {
	enableRawMode();
	initEditor();
	
	if(argc >= 2) {
		editorOpen(argv[1]);
	}

	while (1) {
		editorRefreshScreen();
		editorProcessKeypress();
	}
	
	return 0;
}
