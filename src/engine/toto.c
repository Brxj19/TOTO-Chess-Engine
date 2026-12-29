/*****************************************************\
 =====================================================

 * =============*<TOTO CHESS ENGINE(TCE)>*============*
 * =====================Brxj19========================*
 
 =====================================================
\*****************************************************/


/*****************************************************\
  ====================================================
    =================    headers    ================
  ====================================================
\*****************************************************/


// system headers
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <errno.h>
#ifdef WIN64
    #include <windows.h>
#else
    # include <sys/time.h>
    # include <sys/select.h>
    # include <time.h>
    # include <fcntl.h>
    # include <signal.h>
    # include <sys/mman.h>
    # include <sys/wait.h>
#endif

// include NNUE wrapper header
#include "sf_nnue/sf_nnue.h"
#include "tce_nnue/tce_nnue.h"
#include "book/book.h"
#include "version.h"

// define bitboard data type
#define U64 unsigned long long

// FEN dedug positions
#define empty_board "8/8/8/8/8/8/8/8 b - - "
#define start_position "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1 "
#define tricky_position "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1 "
#define killer_position "rnbqkb1r/pp1p1pPp/8/2p1pP2/1P1P4/3P3P/P1P1P3/RNBQKBNR w KQkq e6 0 1"
#define cmk_position "r2q1rk1/ppp2ppp/2n1bn2/2b1p3/3pP3/3P1NPP/PPP1NPB1/R1BQ1RK1 b - - 0 9 "
#define repetitions "2r3k1/R7/8/1R6/8/8/P4KPP/8 w - - 0 40 "

// board squares
enum {
    a8, b8, c8, d8, e8, f8, g8, h8,
    a7, b7, c7, d7, e7, f7, g7, h7,
    a6, b6, c6, d6, e6, f6, g6, h6,
    a5, b5, c5, d5, e5, f5, g5, h5,
    a4, b4, c4, d4, e4, f4, g4, h4,
    a3, b3, c3, d3, e3, f3, g3, h3,
    a2, b2, c2, d2, e2, f2, g2, h2,
    a1, b1, c1, d1, e1, f1, g1, h1, 
    no_sq
};

// encode pieces
enum { P, N, B, R, Q, K, p, n, b, r, q, k };

// sides to move (colors)
enum { white, black, both };

// bishop and rook
enum { rook, bishop };

// castling rights binary encoding

/*

    bin  dec
    
   0001    1  white king can castle to the king side
   0010    2  white king can castle to the queen side
   0100    4  black king can castle to the king side
   1000    8  black king can castle to the queen side

   examples

   1111       both sides an castle both directions
   1001       black king => queen side
              white king => king side

*/

enum { wk = 1, wq = 2, bk = 4, bq = 8 };

// convert squares to coordinates
const char *square_to_coordinates[] = {
    "a8", "b8", "c8", "d8", "e8", "f8", "g8", "h8",
    "a7", "b7", "c7", "d7", "e7", "f7", "g7", "h7",
    "a6", "b6", "c6", "d6", "e6", "f6", "g6", "h6",
    "a5", "b5", "c5", "d5", "e5", "f5", "g5", "h5",
    "a4", "b4", "c4", "d4", "e4", "f4", "g4", "h4",
    "a3", "b3", "c3", "d3", "e3", "f3", "g3", "h3",
    "a2", "b2", "c2", "d2", "e2", "f2", "g2", "h2",
    "a1", "b1", "c1", "d1", "e1", "f1", "g1", "h1",
};

// ASCII pieces
char ascii_pieces[12] = "PNBRQKpnbrqk";

// unicode pieces
char *unicode_pieces[12] = {"♙", "♘", "♗", "♖", "♕", "♔", "♟︎", "♞", "♝", "♜", "♛", "♚"};

// promoted pieces
char promoted_pieces[] = {
    [Q] = 'q',
    [R] = 'r',
    [B] = 'b',
    [N] = 'n',
    [q] = 'q',
    [r] = 'r',
    [b] = 'b',
    [n] = 'n'
};


/**********************************\
 ==================================
 
            Chess board
 
 ==================================
\**********************************/

/*
                            WHITE PIECES


        Pawns                  Knights              Bishops
        
  8  0 0 0 0 0 0 0 0    8  0 0 0 0 0 0 0 0    8  0 0 0 0 0 0 0 0
  7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0
  6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0
  5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0
  4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0
  3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0
  2  1 1 1 1 1 1 1 1    2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0
  1  0 0 0 0 0 0 0 0    1  0 1 0 0 0 0 1 0    1  0 0 1 0 0 1 0 0

     a b c d e f g h       a b c d e f g h       a b c d e f g h


         Rooks                 Queens                 King

  8  0 0 0 0 0 0 0 0    8  0 0 0 0 0 0 0 0    8  0 0 0 0 0 0 0 0
  7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0
  6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0
  5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0
  4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0
  3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0
  2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0
  1  1 0 0 0 0 0 0 1    1  0 0 0 1 0 0 0 0    1  0 0 0 0 1 0 0 0

     a b c d e f g h       a b c d e f g h       a b c d e f g h


                            BLACK PIECES


        Pawns                  Knights              Bishops
        
  8  0 0 0 0 0 0 0 0    8  0 1 0 0 0 0 1 0    8  0 0 1 0 0 1 0 0
  7  1 1 1 1 1 1 1 1    7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0
  6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0
  5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0
  4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0
  3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0
  2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0
  1  0 0 0 0 0 0 0 0    1  0 0 0 0 0 0 0 0    1  0 0 0 0 0 0 0 0

     a b c d e f g h       a b c d e f g h       a b c d e f g h


         Rooks                 Queens                 King

  8  1 0 0 0 0 0 0 1    8  0 0 0 1 0 0 0 0    8  0 0 0 0 1 0 0 0
  7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0    7  0 0 0 0 0 0 0 0
  6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0
  5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0
  4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0
  3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0
  2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0    2  0 0 0 0 0 0 0 0
  1  0 0 0 0 0 0 0 0    1  0 0 0 0 0 0 0 0    1  0 0 0 0 0 0 0 0

     a b c d e f g h       a b c d e f g h       a b c d e f g h



                             OCCUPANCIES


     White occupancy       Black occupancy       All occupancies

  8  0 0 0 0 0 0 0 0    8  1 1 1 1 1 1 1 1    8  1 1 1 1 1 1 1 1
  7  0 0 0 0 0 0 0 0    7  1 1 1 1 1 1 1 1    7  1 1 1 1 1 1 1 1
  6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0    6  0 0 0 0 0 0 0 0
  5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0    5  0 0 0 0 0 0 0 0
  4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0    4  0 0 0 0 0 0 0 0
  3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0    3  0 0 0 0 0 0 0 0
  2  1 1 1 1 1 1 1 1    2  0 0 0 0 0 0 0 0    2  1 1 1 1 1 1 1 1
  1  1 1 1 1 1 1 1 1    1  0 0 0 0 0 0 0 0    1  1 1 1 1 1 1 1 1



                            ALL TOGETHER

                        8  ♜ ♞ ♝ ♛ ♚ ♝ ♞ ♜
                        7  ♟︎ ♟︎ ♟︎ ♟︎ ♟︎ ♟︎ ♟︎ ♟︎
                        6  . . . . . . . .
                        5  . . . . . . . .
                        4  . . . . . . . .
                        3  . . . . . . . .
                        2  ♙ ♙ ♙ ♙ ♙ ♙ ♙ ♙
                        1  ♖ ♘ ♗ ♕ ♔ ♗ ♘ ♖

                           a b c d e f g h

*/

// piece bitboards
U64 bitboards[12];

// occupancy bitboards
U64 occupancies[3];

// side to move
int side;

// enpassant square
int enpassant = no_sq; 

// castling rights
int castle;

// "almost" unique position identifier aka hash key or position key
U64 hash_key;

// positions repetition table
// (only positions since the last irreversible move are kept, plus the current search line)
#define repetition_table_size 1024
U64 repetition_table[repetition_table_size];

// repetition index
int repetition_index;

// half move counter
int ply;

// fifty move rule counter
int fifty;

// folder the engine was started from (with the last slash, empty if unknown)
char engine_folder[4096] = "";
#define file_path_size 8192

#define default_eval_file "nn-ad9b42354671.nnue"

// opening book, and how much worse a move may be to be played for a change (in search units, 0 is off)
#define default_book_file "toto-book.bin"
#define variety_moves 12
int own_book = 1;
int variety = 0;

// how many of the best moves the search reports (UCI option MultiPV)
#define max_multi_pv 20
int multi_pv = 1;

// half moves of both sides since the start of the game
int game_ply = 0;

// each backend remembers its own network, so switching backends never mixes them up
char stockfishEvalFile[file_path_size] = default_eval_file;
int stockfishNnueLoaded = 0;

enum { eval_backend_stockfish, eval_backend_tce };
int evalBackend = eval_backend_tce;
int tceNnueLoaded = 0;
int tceNnueFallbackWarned = 0;


/**********************************\
 ==================================
 
       Time controls variables
 
 ==================================
\**********************************/

// exit from engine flag
int quit = 0;

// "go infinite": keep the best move until the GUI sends "stop"
int infinite = 0;

// no depth, time or node limit, so only GUI input can end the search
int open_ended = 0;

// UCI "nodes" limit (0 means no limit)
unsigned long long node_limit = 0;

// iterative deepening depth currently being searched
int root_depth = 0;

// nodes searched (or leaf nodes counted by perft)
U64 nodes;

// moves the clock has to last for when the GUI doesn't say (long games run dry with less)
#define default_moves_to_go 40

// UCI "movestogo" command moves counter
int movestogo = default_moves_to_go;

// UCI "movetime" command time counter
int movetime = -1;

// most time to spend on the current move (ms)
int ttime = -1;

// UCI "inc" command's time increment holder
int inc = 0;

// UCI "starttime" command time holder
long long starttime = 0;

// UCI "stoptime" command time holder
long long stoptime = 0;

// variable to flag time control availability
int timeset = 0;

// time after which a clear best move is played without another iteration (ms), 0 if the whole time may be used
int softtime = 0;

// nodes spent on the best root move of the current iteration
U64 root_best_nodes;

// variable to flag when the time is up
int stopped = 0;

int fixedDepth = 64;

/**********************************\
 ==================================
 
       Miscellaneous functions
 
 ==================================
\**********************************/

// get time in milliseconds (monotonic, so clock changes can't affect a search)
long long get_time_ms()
{
    #ifdef WIN64
        return (long long)GetTickCount64();
    #else
        struct timespec time_value;
        clock_gettime(CLOCK_MONOTONIC, &time_value);
        return (long long)time_value.tv_sec * 1000 + time_value.tv_nsec / 1000000;
    #endif
}

/*

  Function to "listen" to GUI's input during search.
  It's waiting for the user input from STDIN.
  OS dependent.
  
  First Richard Allbert aka BluefeverSoftware grabbed it from somewhere...
  
  
*/
  
int input_waiting()
{
    #ifndef WIN32
        fd_set readfds;
        struct timeval tv;
        FD_ZERO (&readfds);
        FD_SET (fileno(stdin), &readfds);
        tv.tv_sec=0; tv.tv_usec=0;
        select(16, &readfds, 0, 0, &tv);

        return (FD_ISSET(fileno(stdin), &readfds));
    #else
        static int init = 0, pipe;
        static HANDLE inh;
        DWORD dw;

        if (!init)
        {
            init = 1;
            inh = GetStdHandle(STD_INPUT_HANDLE);
            pipe = !GetConsoleMode(inh, &dw);
            if (!pipe)
            {
                SetConsoleMode(inh, dw & ~(ENABLE_MOUSE_INPUT|ENABLE_WINDOW_INPUT));
                FlushConsoleInputBuffer(inh);
            }
        }
        
        if (pipe)
        {
           if (!PeekNamedPipe(inh, NULL, 0, NULL, &dw, NULL)) return 1;
           return dw;
        }
        
        else
        {
           GetNumberOfConsoleInputEvents(inh, &dw);
           return dw <= 1 ? 0 : dw;
        }

    #endif
}

/*
  All input goes through one buffer, so commands that arrive during
  a search are kept for later instead of being lost.
*/

// bytes received but not processed yet
static char *input_buffer = NULL;
static size_t input_length = 0;
static size_t input_capacity = 0;

// STDIN has been closed
static int input_closed = 0;

// append available bytes to the input buffer (blocks if there are none)
static void fill_input_buffer()
{
    // grow buffer if needed
    if (input_capacity - input_length < 4096)
    {
        size_t capacity = input_capacity ? input_capacity * 2 : 16384;
        char *buffer = (char *)realloc(input_buffer, capacity);
        
        // out of memory
        if (buffer == NULL)
        {
            input_closed = 1;
            return;
        }
        
        input_buffer = buffer;
        input_capacity = capacity;
    }
    
    // read bytes from STDIN
    int bytes = read(fileno(stdin), input_buffer + input_length, 4096);
    
    if (bytes > 0)
        input_length += bytes;
    
    // end of input or an error other than an interrupted read
    else if (bytes == 0 || errno != EINTR)
        input_closed = 1;
}

// take the next complete line out of the buffer (NULL if there is none yet)
static char *next_input_line(int peek)
{
    static char *line = NULL;
    
    if (input_length == 0)
        return NULL;
    
    char *end = (char *)memchr(input_buffer, '\n', input_length);
    
    // the last line may lack a new line character
    if (end == NULL && !input_closed)
        return NULL;
    
    size_t length = end ? (size_t)(end - input_buffer) : input_length;
    char *copy = (char *)realloc(line, length + 1);
    
    if (copy == NULL)
        return NULL;
    
    line = copy;
    memcpy(line, input_buffer, length);
    line[length] = '\0';
    
    // strip Windows line ending
    if (length && line[length - 1] == '\r')
        line[length - 1] = '\0';
    
    // drop the line from the buffer
    if (!peek)
    {
        size_t used = end ? length + 1 : length;
        input_length -= used;
        memmove(input_buffer, input_buffer + used, input_length);
    }
    
    return line;
}

// read GUI/user input during search
void read_input()
{
    char *line;
    
    // "listen" to STDIN
    while (!input_closed && input_waiting())
        fill_input_buffer();
    
    while (!stopped && (line = next_input_line(1)) != NULL)
    {
        // GUI checks if the engine is alive, the search goes on
        if (strncmp(line, "isready", 7) == 0)
        {
            printf("readyok\n");
            fflush(stdout);
        }
        
        // tell engine to stop calculating
        else if (strncmp(line, "stop", 4) == 0)
            stopped = 1;
        
        // tell engine to stop calculating and to terminate execution
        else if (strncmp(line, "quit", 4) == 0)
        {
            quit = 1;
            stopped = 1;
        }
        
        // any other command waits until the search is over
        else if (line[0] != '\0')
        {
            // which would never happen without a limit
            if (open_ended) stopped = 1;
            return;
        }
        
        // command has been processed
        next_input_line(0);
    }
    
    // nobody is left to stop the search
    if (input_closed && open_ended) stopped = 1;
}

/*
  With several threads the main search gets helpers. They search the same position and share
  only the hash table, so the main search finds many positions there already.
  A helper is a copy of the whole process (fork), because the search lives in global variables.
*/
#define max_threads 64

// number of searches at the same time, option "Threads" (never more than the computer has cores)
static int threads = 1;

// 0 in the main process, helpers count from 1
static int helper_number = 0;

// running helpers of the main process
static int helpers_count = 0;

// nodes searched by every helper, in memory that all processes share
static volatile U64 *helper_nodes = NULL;

// nodes of the main search and its helpers
static U64 get_all_nodes()
{
    U64 all_nodes = nodes;
    
    for (int helper = 1; helper <= helpers_count; helper++)
        all_nodes += helper_nodes[helper];
    
    return all_nodes;
}

#ifndef WIN64
// the process that started this helper
static pid_t main_process;
#endif

// a bridge function to interact between search and GUI input
static void communicate() {
    #ifndef WIN64
    // the main process alone talks to the GUI and stops its helpers
    if (helper_number)
    {
        helper_nodes[helper_number] = nodes;
        
        // it's gone without stopping this helper
        if (getppid() != main_process) _exit(0);
        return;
    }
    #endif
    
	// if time is up break here (depth 1 always completes, so there is a move to play)
    if(timeset == 1 && root_depth > 1 && get_time_ms() >= stoptime) {
		// tell engine to stop calculating
		stopped = 1;
	}
	
    // same for the node limit
    if (node_limit && root_depth > 1 && get_all_nodes() >= node_limit)
        stopped = 1;
	
    // read GUI input
	read_input();
}

/**********************************\
 ==================================
 
           Random numbers
 
 ==================================
\**********************************/

// pseudo random number state
unsigned int random_state = 1804289383;

// generate 32-bit pseudo legal numbers
unsigned int get_random_U32_number()
{
    // get current state
    unsigned int number = random_state;
    
    // XOR shift algorithm
    number ^= number << 13;
    number ^= number >> 17;
    number ^= number << 5;
    
    // update random number state
    random_state = number;
    
    // return random number
    return number;
}

// generate 64-bit pseudo legal numbers
U64 get_random_U64_number()
{
    // define 4 random numbers
    U64 n1, n2, n3, n4;
    
    // init random numbers slicing 16 bits from MS1B side
    n1 = (U64)(get_random_U32_number()) & 0xFFFF;
    n2 = (U64)(get_random_U32_number()) & 0xFFFF;
    n3 = (U64)(get_random_U32_number()) & 0xFFFF;
    n4 = (U64)(get_random_U32_number()) & 0xFFFF;
    
    // return random number
    return n1 | (n2 << 16) | (n3 << 32) | (n4 << 48);
}

// generate magic number candidate
U64 generate_magic_number()
{
    return get_random_U64_number() & get_random_U64_number() & get_random_U64_number();
}


/**********************************\
 ==================================
 
          Bit manipulations
 
 ==================================
\**********************************/

// set/get/pop bit macros
#define set_bit(bitboard, square) ((bitboard) |= (1ULL << (square)))
#define get_bit(bitboard, square) ((bitboard) & (1ULL << (square)))
#define pop_bit(bitboard, square) ((bitboard) &= ~(1ULL << (square)))

// count bits within a bitboard
static inline int count_bits(U64 bitboard)
{
    return __builtin_popcountll(bitboard);
}

// get least significant 1st bit index (-1 on empty bitboard)
static inline int get_ls1b_index(U64 bitboard)
{
    return bitboard ? __builtin_ctzll(bitboard) : -1;
}


/**********************************\
 ==================================
 
            Zobrist keys
 
 ==================================
\**********************************/

// random piece keys [piece][square]
U64 piece_keys[12][64];

// random enpassant keys [square]
U64 enpassant_keys[64];

// random castling keys
U64 castle_keys[16];

// random side key
U64 side_key;

/*
    Random numbers for the hash keys (splitmix64). The generator above must not make them: it has
    only 32 bits of state and works with XOR alone, as hash keys do, so all keys made of its numbers
    hold just 32 bits of information. Different positions then share a key in every longer search.
*/
static U64 next_key(U64 *state)
{
    U64 number = *state += 0x9e3779b97f4a7c15ULL;
    
    number = (number ^ (number >> 30)) * 0xbf58476d1ce4e5b9ULL;
    number = (number ^ (number >> 27)) * 0x94d049bb133111ebULL;
    return number ^ (number >> 31);
}

// init random hash keys
void init_random_keys()
{
    // any fixed start value
    U64 state = 1804289383;

    // loop over piece codes
    for (int piece = P; piece <= k; piece++)
    {
        // loop over board squares
        for (int square = 0; square < 64; square++)
            // init random piece keys
            piece_keys[piece][square] = next_key(&state);
    }
    
    // loop over board squares
    for (int square = 0; square < 64; square++)
        // init random enpassant keys
        enpassant_keys[square] = next_key(&state);
    
    // loop over castling keys
    for (int index = 0; index < 16; index++)
        // init castling keys
        castle_keys[index] = next_key(&state);
        
    // init random side key
    side_key = next_key(&state);
}

// generate "almost" unique position ID aka hash key from scratch
U64 generate_hash_key()
{
    // final hash key
    U64 final_key = 0ULL;
    
    // temp piece bitboard copy
    U64 bitboard;
    
    // loop over piece bitboards
    for (int piece = P; piece <= k; piece++)
    {
        // init piece bitboard copy
        bitboard = bitboards[piece];
        
        // loop over the pieces within a bitboard
        while (bitboard)
        {
            // init square occupied by the piece
            int square = get_ls1b_index(bitboard);
            
            // hash piece
            final_key ^= piece_keys[piece][square];
            
            // pop LS1B
            pop_bit(bitboard, square);
        }
    }
    
    // if enpassant square is on board
    if (enpassant != no_sq)
        // hash enpassant
        final_key ^= enpassant_keys[enpassant];
    
    // hash castling rights
    final_key ^= castle_keys[castle];
    
    // hash the side only if black is to move
    if (side == black) final_key ^= side_key;
    
    // return generated hash key
    return final_key;
}


/**********************************\
 ==================================
 
           Input & Output
 
 ==================================
\**********************************/

// print bitboard
void print_bitboard(U64 bitboard)
{
    // print offset
    printf("\n");

    // loop over board ranks
    for (int rank = 0; rank < 8; rank++)
    {
        // loop over board files
        for (int file = 0; file < 8; file++)
        {
            // convert file & rank into square index
            int square = rank * 8 + file;
            
            // print ranks
            if (!file)
                printf("  %d ", 8 - rank);
            
            // print bit state (either 1 or 0)
            printf(" %d", get_bit(bitboard, square) ? 1 : 0);
            
        }
        
        // print new line every rank
        printf("\n");
    }
    
    // print board files
    printf("\n     a b c d e f g h\n\n");
    
    // print bitboard as unsigned decimal number
    printf("     Bitboard: %llud\n\n", bitboard);
}

// print board
void print_board()
{
    // print offset
    printf("\n");

    // loop over board ranks
    for (int rank = 0; rank < 8; rank++)
    {
        // loop ober board files
        for (int file = 0; file < 8; file++)
        {
            // init square
            int square = rank * 8 + file;
            
            // print ranks
            if (!file)
                printf("  %d ", 8 - rank);
            
            // define piece variable
            int piece = -1;
            
            // loop over all piece bitboards
            for (int bb_piece = P; bb_piece <= k; bb_piece++)
            {
                // if there is a piece on current square
                if (get_bit(bitboards[bb_piece], square))
                    // get piece code
                    piece = bb_piece;
            }
            
            // print different piece set depending on OS
            #ifdef WIN64
                printf(" %c", (piece == -1) ? '.' : ascii_pieces[piece]);
            #else
                printf(" %s", (piece == -1) ? "." : unicode_pieces[piece]);
            #endif
        }
        
        // print new line every rank
        printf("\n");
    }
    
    // print board files
    printf("\n     a b c d e f g h\n\n");
    
    // print side to move
    printf("     Side:     %s\n", !side ? "white" : "black");
    
    // print enpassant square
    printf("     Enpassant:   %s\n", (enpassant != no_sq) ? square_to_coordinates[enpassant] : "no");
    
    // print castling rights
    printf("     Castling:  %c%c%c%c\n\n", (castle & wk) ? 'K' : '-',
                                           (castle & wq) ? 'Q' : '-',
                                           (castle & bk) ? 'k' : '-',
                                           (castle & bq) ? 'q' : '-');
    
    // print hash key
    printf("     Hash key:  %llx\n", hash_key);
    
    // fifty move rule counter
    printf("     Fifty move: %d\n\n", fifty);
}

/**********************************\
 ==================================
 
              Attacks
 
 ==================================
\**********************************/

/* 
     not A file          not H file         not HG files      not AB files
      bitboard            bitboard            bitboard          bitboard

 8  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 7  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 6  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 5  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 4  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 3  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 2  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
 1  0 1 1 1 1 1 1 1    1 1 1 1 1 1 1 0    1 1 1 1 1 1 0 0    0 0 1 1 1 1 1 1
    
    a b c d e f g h    a b c d e f g h    a b c d e f g h    a b c d e f g h

*/

// not A file constant
const U64 not_a_file = 18374403900871474942ULL;

// not H file constant
const U64 not_h_file = 9187201950435737471ULL;

// not HG file constant
const U64 not_hg_file = 4557430888798830399ULL;

// not AB file constant
const U64 not_ab_file = 18229723555195321596ULL;

// bishop relevant occupancy bit count for every square on board
const int bishop_relevant_bits[64] = {
    6, 5, 5, 5, 5, 5, 5, 6, 
    5, 5, 5, 5, 5, 5, 5, 5, 
    5, 5, 7, 7, 7, 7, 5, 5, 
    5, 5, 7, 9, 9, 7, 5, 5, 
    5, 5, 7, 9, 9, 7, 5, 5, 
    5, 5, 7, 7, 7, 7, 5, 5, 
    5, 5, 5, 5, 5, 5, 5, 5, 
    6, 5, 5, 5, 5, 5, 5, 6
};

// rook relevant occupancy bit count for every square on board
const int rook_relevant_bits[64] = {
    12, 11, 11, 11, 11, 11, 11, 12, 
    11, 10, 10, 10, 10, 10, 10, 11, 
    11, 10, 10, 10, 10, 10, 10, 11, 
    11, 10, 10, 10, 10, 10, 10, 11, 
    11, 10, 10, 10, 10, 10, 10, 11, 
    11, 10, 10, 10, 10, 10, 10, 11, 
    11, 10, 10, 10, 10, 10, 10, 11, 
    12, 11, 11, 11, 11, 11, 11, 12
};

// rook magic numbers
U64 rook_magic_numbers[64] = {
    0x8a80104000800020ULL,
    0x140002000100040ULL,
    0x2801880a0017001ULL,
    0x100081001000420ULL,
    0x200020010080420ULL,
    0x3001c0002010008ULL,
    0x8480008002000100ULL,
    0x2080088004402900ULL,
    0x800098204000ULL,
    0x2024401000200040ULL,
    0x100802000801000ULL,
    0x120800800801000ULL,
    0x208808088000400ULL,
    0x2802200800400ULL,
    0x2200800100020080ULL,
    0x801000060821100ULL,
    0x80044006422000ULL,
    0x100808020004000ULL,
    0x12108a0010204200ULL,
    0x140848010000802ULL,
    0x481828014002800ULL,
    0x8094004002004100ULL,
    0x4010040010010802ULL,
    0x20008806104ULL,
    0x100400080208000ULL,
    0x2040002120081000ULL,
    0x21200680100081ULL,
    0x20100080080080ULL,
    0x2000a00200410ULL,
    0x20080800400ULL,
    0x80088400100102ULL,
    0x80004600042881ULL,
    0x4040008040800020ULL,
    0x440003000200801ULL,
    0x4200011004500ULL,
    0x188020010100100ULL,
    0x14800401802800ULL,
    0x2080040080800200ULL,
    0x124080204001001ULL,
    0x200046502000484ULL,
    0x480400080088020ULL,
    0x1000422010034000ULL,
    0x30200100110040ULL,
    0x100021010009ULL,
    0x2002080100110004ULL,
    0x202008004008002ULL,
    0x20020004010100ULL,
    0x2048440040820001ULL,
    0x101002200408200ULL,
    0x40802000401080ULL,
    0x4008142004410100ULL,
    0x2060820c0120200ULL,
    0x1001004080100ULL,
    0x20c020080040080ULL,
    0x2935610830022400ULL,
    0x44440041009200ULL,
    0x280001040802101ULL,
    0x2100190040002085ULL,
    0x80c0084100102001ULL,
    0x4024081001000421ULL,
    0x20030a0244872ULL,
    0x12001008414402ULL,
    0x2006104900a0804ULL,
    0x1004081002402ULL
};

// bishop magic numbers
U64 bishop_magic_numbers[64] = {
    0x40040844404084ULL,
    0x2004208a004208ULL,
    0x10190041080202ULL,
    0x108060845042010ULL,
    0x581104180800210ULL,
    0x2112080446200010ULL,
    0x1080820820060210ULL,
    0x3c0808410220200ULL,
    0x4050404440404ULL,
    0x21001420088ULL,
    0x24d0080801082102ULL,
    0x1020a0a020400ULL,
    0x40308200402ULL,
    0x4011002100800ULL,
    0x401484104104005ULL,
    0x801010402020200ULL,
    0x400210c3880100ULL,
    0x404022024108200ULL,
    0x810018200204102ULL,
    0x4002801a02003ULL,
    0x85040820080400ULL,
    0x810102c808880400ULL,
    0xe900410884800ULL,
    0x8002020480840102ULL,
    0x220200865090201ULL,
    0x2010100a02021202ULL,
    0x152048408022401ULL,
    0x20080002081110ULL,
    0x4001001021004000ULL,
    0x800040400a011002ULL,
    0xe4004081011002ULL,
    0x1c004001012080ULL,
    0x8004200962a00220ULL,
    0x8422100208500202ULL,
    0x2000402200300c08ULL,
    0x8646020080080080ULL,
    0x80020a0200100808ULL,
    0x2010004880111000ULL,
    0x623000a080011400ULL,
    0x42008c0340209202ULL,
    0x209188240001000ULL,
    0x400408a884001800ULL,
    0x110400a6080400ULL,
    0x1840060a44020800ULL,
    0x90080104000041ULL,
    0x201011000808101ULL,
    0x1a2208080504f080ULL,
    0x8012020600211212ULL,
    0x500861011240000ULL,
    0x180806108200800ULL,
    0x4000020e01040044ULL,
    0x300000261044000aULL,
    0x802241102020002ULL,
    0x20906061210001ULL,
    0x5a84841004010310ULL,
    0x4010801011c04ULL,
    0xa010109502200ULL,
    0x4a02012000ULL,
    0x500201010098b028ULL,
    0x8040002811040900ULL,
    0x28000010020204ULL,
    0x6000020202d0240ULL,
    0x8918844842082200ULL,
    0x4010011029020020ULL
};

// pawn attacks table [side][square]
U64 pawn_attacks[2][64];

// knight attacks table [square]
U64 knight_attacks[64];

// king attacks table [square]
U64 king_attacks[64];

// bishop attack masks
U64 bishop_masks[64];

// rook attack masks
U64 rook_masks[64];

// bishop attacks table [square][occupancies]
U64 bishop_attacks[64][512];

// rook attacks rable [square][occupancies]
U64 rook_attacks[64][4096];

// generate pawn attacks
U64 mask_pawn_attacks(int side, int square)
{
    // result attacks bitboard
    U64 attacks = 0ULL;

    // piece bitboard
    U64 bitboard = 0ULL;
    
    // set piece on board
    set_bit(bitboard, square);
    
    // white pawns
    if (!side)
    {
        // generate pawn attacks
        if ((bitboard >> 7) & not_a_file) attacks |= (bitboard >> 7);
        if ((bitboard >> 9) & not_h_file) attacks |= (bitboard >> 9);
    }
    
    // black pawns
    else
    {
        // generate pawn attacks
        if ((bitboard << 7) & not_h_file) attacks |= (bitboard << 7);
        if ((bitboard << 9) & not_a_file) attacks |= (bitboard << 9);    
    }
    
    // return attack map
    return attacks;
}

// generate knight attacks
U64 mask_knight_attacks(int square)
{
    // result attacks bitboard
    U64 attacks = 0ULL;

    // piece bitboard
    U64 bitboard = 0ULL;
    
    // set piece on board
    set_bit(bitboard, square);
    
    // generate knight attacks
    if ((bitboard >> 17) & not_h_file) attacks |= (bitboard >> 17);
    if ((bitboard >> 15) & not_a_file) attacks |= (bitboard >> 15);
    if ((bitboard >> 10) & not_hg_file) attacks |= (bitboard >> 10);
    if ((bitboard >> 6) & not_ab_file) attacks |= (bitboard >> 6);
    if ((bitboard << 17) & not_a_file) attacks |= (bitboard << 17);
    if ((bitboard << 15) & not_h_file) attacks |= (bitboard << 15);
    if ((bitboard << 10) & not_ab_file) attacks |= (bitboard << 10);
    if ((bitboard << 6) & not_hg_file) attacks |= (bitboard << 6);

    // return attack map
    return attacks;
}

// generate king attacks
U64 mask_king_attacks(int square)
{
    // result attacks bitboard
    U64 attacks = 0ULL;

    // piece bitboard
    U64 bitboard = 0ULL;
    
    // set piece on board
    set_bit(bitboard, square);
    
    // generate king attacks
    if (bitboard >> 8) attacks |= (bitboard >> 8);
    if ((bitboard >> 9) & not_h_file) attacks |= (bitboard >> 9);
    if ((bitboard >> 7) & not_a_file) attacks |= (bitboard >> 7);
    if ((bitboard >> 1) & not_h_file) attacks |= (bitboard >> 1);
    if (bitboard << 8) attacks |= (bitboard << 8);
    if ((bitboard << 9) & not_a_file) attacks |= (bitboard << 9);
    if ((bitboard << 7) & not_h_file) attacks |= (bitboard << 7);
    if ((bitboard << 1) & not_a_file) attacks |= (bitboard << 1);
    
    // return attack map
    return attacks;
}

// mask bishop attacks
U64 mask_bishop_attacks(int square)
{
    // result attacks bitboard
    U64 attacks = 0ULL;
    
    // init ranks & files
    int r, f;
    
    // init target rank & files
    int tr = square / 8;
    int tf = square % 8;
    
    // mask relevant bishop occupancy bits
    for (r = tr + 1, f = tf + 1; r <= 6 && f <= 6; r++, f++) attacks |= (1ULL << (r * 8 + f));
    for (r = tr - 1, f = tf + 1; r >= 1 && f <= 6; r--, f++) attacks |= (1ULL << (r * 8 + f));
    for (r = tr + 1, f = tf - 1; r <= 6 && f >= 1; r++, f--) attacks |= (1ULL << (r * 8 + f));
    for (r = tr - 1, f = tf - 1; r >= 1 && f >= 1; r--, f--) attacks |= (1ULL << (r * 8 + f));
    
    // return attack map
    return attacks;
}

// mask rook attacks
U64 mask_rook_attacks(int square)
{
    // result attacks bitboard
    U64 attacks = 0ULL;
    
    // init ranks & files
    int r, f;
    
    // init target rank & files
    int tr = square / 8;
    int tf = square % 8;
    
    // mask relevant rook occupancy bits
    for (r = tr + 1; r <= 6; r++) attacks |= (1ULL << (r * 8 + tf));
    for (r = tr - 1; r >= 1; r--) attacks |= (1ULL << (r * 8 + tf));
    for (f = tf + 1; f <= 6; f++) attacks |= (1ULL << (tr * 8 + f));
    for (f = tf - 1; f >= 1; f--) attacks |= (1ULL << (tr * 8 + f));
    
    // return attack map
    return attacks;
}

// generate bishop attacks on the fly
U64 bishop_attacks_on_the_fly(int square, U64 block)
{
    // result attacks bitboard
    U64 attacks = 0ULL;
    
    // init ranks & files
    int r, f;
    
    // init target rank & files
    int tr = square / 8;
    int tf = square % 8;
    
    // generate bishop atacks
    for (r = tr + 1, f = tf + 1; r <= 7 && f <= 7; r++, f++)
    {
        attacks |= (1ULL << (r * 8 + f));
        if ((1ULL << (r * 8 + f)) & block) break;
    }
    
    for (r = tr - 1, f = tf + 1; r >= 0 && f <= 7; r--, f++)
    {
        attacks |= (1ULL << (r * 8 + f));
        if ((1ULL << (r * 8 + f)) & block) break;
    }
    
    for (r = tr + 1, f = tf - 1; r <= 7 && f >= 0; r++, f--)
    {
        attacks |= (1ULL << (r * 8 + f));
        if ((1ULL << (r * 8 + f)) & block) break;
    }
    
    for (r = tr - 1, f = tf - 1; r >= 0 && f >= 0; r--, f--)
    {
        attacks |= (1ULL << (r * 8 + f));
        if ((1ULL << (r * 8 + f)) & block) break;
    }
    
    // return attack map
    return attacks;
}

// generate rook attacks on the fly
U64 rook_attacks_on_the_fly(int square, U64 block)
{
    // result attacks bitboard
    U64 attacks = 0ULL;
    
    // init ranks & files
    int r, f;
    
    // init target rank & files
    int tr = square / 8;
    int tf = square % 8;
    
    // generate rook attacks
    for (r = tr + 1; r <= 7; r++)
    {
        attacks |= (1ULL << (r * 8 + tf));
        if ((1ULL << (r * 8 + tf)) & block) break;
    }
    
    for (r = tr - 1; r >= 0; r--)
    {
        attacks |= (1ULL << (r * 8 + tf));
        if ((1ULL << (r * 8 + tf)) & block) break;
    }
    
    for (f = tf + 1; f <= 7; f++)
    {
        attacks |= (1ULL << (tr * 8 + f));
        if ((1ULL << (tr * 8 + f)) & block) break;
    }
    
    for (f = tf - 1; f >= 0; f--)
    {
        attacks |= (1ULL << (tr * 8 + f));
        if ((1ULL << (tr * 8 + f)) & block) break;
    }
    
    // return attack map
    return attacks;
}

// init leaper pieces attacks
void init_leapers_attacks()
{
    // loop over 64 board squares
    for (int square = 0; square < 64; square++)
    {
        // init pawn attacks
        pawn_attacks[white][square] = mask_pawn_attacks(white, square);
        pawn_attacks[black][square] = mask_pawn_attacks(black, square);
        
        // init knight attacks
        knight_attacks[square] = mask_knight_attacks(square);
        
        // init king attacks
        king_attacks[square] = mask_king_attacks(square);
    }
}

// set occupancies
U64 set_occupancy(int index, int bits_in_mask, U64 attack_mask)
{
    // occupancy map
    U64 occupancy = 0ULL;
    
    // loop over the range of bits within attack mask
    for (int count = 0; count < bits_in_mask; count++)
    {
        // get LS1B index of attacks mask
        int square = get_ls1b_index(attack_mask);
        
        // pop LS1B in attack map
        pop_bit(attack_mask, square);
        
        // make sure occupancy is on board
        if (index & (1 << count))
            // populate occupancy map
            occupancy |= (1ULL << square);
    }
    
    // return occupancy map
    return occupancy;
}


/**********************************\
 ==================================
 
               Magics
 
 ==================================
\**********************************/

// find appropriate magic number
U64 find_magic_number(int square, int relevant_bits, int bishop)
{
    // init occupancies
    U64 occupancies[4096];
    
    // init attack tables
    U64 attacks[4096];
    
    // init used attacks
    U64 used_attacks[4096];
    
    // init attack mask for a current piece
    U64 attack_mask = bishop ? mask_bishop_attacks(square) : mask_rook_attacks(square);
    
    // init occupancy indices
    int occupancy_indices = 1 << relevant_bits;
    
    // loop over occupancy indices
    for (int index = 0; index < occupancy_indices; index++)
    {
        // init occupancies
        occupancies[index] = set_occupancy(index, relevant_bits, attack_mask);
        
        // init attacks
        attacks[index] = bishop ? bishop_attacks_on_the_fly(square, occupancies[index]) :
                                    rook_attacks_on_the_fly(square, occupancies[index]);
    }
    
    // test magic numbers loop
    for (int random_count = 0; random_count < 100000000; random_count++)
    {
        // generate magic number candidate
        U64 magic_number = generate_magic_number();
        
        // skip inappropriate magic numbers
        if (count_bits((attack_mask * magic_number) & 0xFF00000000000000) < 6) continue;
        
        // init used attacks
        memset(used_attacks, 0ULL, sizeof(used_attacks));
        
        // init index & fail flag
        int index, fail;
        
        // test magic index loop
        for (index = 0, fail = 0; !fail && index < occupancy_indices; index++)
        {
            // init magic index
            int magic_index = (int)((occupancies[index] * magic_number) >> (64 - relevant_bits));
            
            // if magic index works
            if (used_attacks[magic_index] == 0ULL)
                // init used attacks
                used_attacks[magic_index] = attacks[index];
            
            // otherwise
            else if (used_attacks[magic_index] != attacks[index])
                // magic index doesn't work
                fail = 1;
        }
        
        // if magic number works
        if (!fail)
            // return it
            return magic_number;
    }
    
    // if magic number doesn't work
    printf("  Magic number fails!\n");
    return 0ULL;
}

// init magic numbers
void init_magic_numbers()
{
    // loop over 64 board squares
    for (int square = 0; square < 64; square++)
        // init rook magic numbers
        rook_magic_numbers[square] = find_magic_number(square, rook_relevant_bits[square], rook);

    // loop over 64 board squares
    for (int square = 0; square < 64; square++)
        // init bishop magic numbers
        bishop_magic_numbers[square] = find_magic_number(square, bishop_relevant_bits[square], bishop);
}

// init slider piece's attack tables
void init_sliders_attacks(int bishop)
{
    // loop over 64 board squares
    for (int square = 0; square < 64; square++)
    {
        // init bishop & rook masks
        bishop_masks[square] = mask_bishop_attacks(square);
        rook_masks[square] = mask_rook_attacks(square);
        
        // init current mask
        U64 attack_mask = bishop ? bishop_masks[square] : rook_masks[square];
        
        // init relevant occupancy bit count
        int relevant_bits_count = count_bits(attack_mask);
        
        // init occupancy indices
        int occupancy_indices = (1 << relevant_bits_count);
        
        // loop over occupancy indices
        for (int index = 0; index < occupancy_indices; index++)
        {
            // bishop
            if (bishop)
            {
                // init current occupancy variation
                U64 occupancy = set_occupancy(index, relevant_bits_count, attack_mask);
                
                // init magic index
                int magic_index = (occupancy * bishop_magic_numbers[square]) >> (64 - bishop_relevant_bits[square]);
                
                // init bishop attacks
                bishop_attacks[square][magic_index] = bishop_attacks_on_the_fly(square, occupancy);
            }
            
            // rook
            else
            {
                // init current occupancy variation
                U64 occupancy = set_occupancy(index, relevant_bits_count, attack_mask);
                
                // init magic index
                int magic_index = (occupancy * rook_magic_numbers[square]) >> (64 - rook_relevant_bits[square]);
                
                // init rook attacks
                rook_attacks[square][magic_index] = rook_attacks_on_the_fly(square, occupancy);
            
            }
        }
    }
}

// get bishop attacks
static inline U64 get_bishop_attacks(int square, U64 occupancy)
{
    // get bishop attacks assuming current board occupancy
    occupancy &= bishop_masks[square];
    occupancy *= bishop_magic_numbers[square];
    occupancy >>= 64 - bishop_relevant_bits[square];
    
    // return bishop attacks
    return bishop_attacks[square][occupancy];
}

// get rook attacks
static inline U64 get_rook_attacks(int square, U64 occupancy)
{
    // get rook attacks assuming current board occupancy
    occupancy &= rook_masks[square];
    occupancy *= rook_magic_numbers[square];
    occupancy >>= 64 - rook_relevant_bits[square];
    
    // return rook attacks
    return rook_attacks[square][occupancy];
}

// get queen attacks
static inline U64 get_queen_attacks(int square, U64 occupancy)
{
    // init result attacks bitboard
    U64 queen_attacks = 0ULL;
    
    // init bishop occupancies
    U64 bishop_occupancy = occupancy;
    
    // init rook occupancies
    U64 rook_occupancy = occupancy;
    
    // get bishop attacks assuming current board occupancy
    bishop_occupancy &= bishop_masks[square];
    bishop_occupancy *= bishop_magic_numbers[square];
    bishop_occupancy >>= 64 - bishop_relevant_bits[square];
    
    // get bishop attacks
    queen_attacks = bishop_attacks[square][bishop_occupancy];
    
    // get rook attacks assuming current board occupancy
    rook_occupancy &= rook_masks[square];
    rook_occupancy *= rook_magic_numbers[square];
    rook_occupancy >>= 64 - rook_relevant_bits[square];
    
    // get rook attacks
    queen_attacks |= rook_attacks[square][rook_occupancy];
    
    // return queen attacks
    return queen_attacks;
}


/**********************************\
 ==================================
 
           Move generator
 
 ==================================
\**********************************/

// is square current given attacked by the current given side
static inline int is_square_attacked(int square, int side)
{
    // attacked by white pawns
    if ((side == white) && (pawn_attacks[black][square] & bitboards[P])) return 1;
    
    // attacked by black pawns
    if ((side == black) && (pawn_attacks[white][square] & bitboards[p])) return 1;
    
    // attacked by knights
    if (knight_attacks[square] & ((side == white) ? bitboards[N] : bitboards[n])) return 1;
    
    // attacked by bishops
    if (get_bishop_attacks(square, occupancies[both]) & ((side == white) ? bitboards[B] : bitboards[b])) return 1;

    // attacked by rooks
    if (get_rook_attacks(square, occupancies[both]) & ((side == white) ? bitboards[R] : bitboards[r])) return 1;    

    // attacked by bishops
    if (get_queen_attacks(square, occupancies[both]) & ((side == white) ? bitboards[Q] : bitboards[q])) return 1;
    
    // attacked by kings
    if (king_attacks[square] & ((side == white) ? bitboards[K] : bitboards[k])) return 1;

    // by default return false
    return 0;
}

// preserve board state
#define copy_board()                                                      \
    U64 bitboards_copy[12], occupancies_copy[3];                          \
    int side_copy, enpassant_copy, castle_copy, fifty_copy;               \
    memcpy(bitboards_copy, bitboards, 96);                                \
    memcpy(occupancies_copy, occupancies, 24);                            \
    side_copy = side, enpassant_copy = enpassant, castle_copy = castle;   \
    fifty_copy = fifty;                                                   \
    U64 hash_key_copy = hash_key;                                         \

// restore board state
#define take_back()                                                       \
    memcpy(bitboards, bitboards_copy, 96);                                \
    memcpy(occupancies, occupancies_copy, 24);                            \
    side = side_copy, enpassant = enpassant_copy, castle = castle_copy;   \
    fifty = fifty_copy;                                                   \
    hash_key = hash_key_copy;                                             \

// can the side to move capture on the enpassant square with a pawn?
// (the square only makes a position different when it can be used)
static inline int is_enpassant_usable(int square, int side)
{
    return (pawn_attacks[side ^ 1][square] & bitboards[(side == white) ? P : p]) != 0;
}

/*
    Parse FEN string.
    
    The whole string is checked before the board is touched: illegal positions
    (missing kings, too many pieces, side to move can capture the king...) would
    break the search. Returns 1 on success, 0 if the position was rejected.
    
    Castling, enpassant and move counters fields may be missing.
*/
int parse_fen(char *fen)
{
    static const char piece_letters[] = "PNBRQKpnbrqk";
    U64 new_bitboards[12] = { 0 };
    int new_side, new_castle = 0, new_enpassant = no_sq, new_fifty = 0;
    int rank = 0, file = 0;
    
    while (*fen == ' ') fen++;
    
    // parse pieces
    for (; *fen && *fen != ' '; fen++)
    {
        const char *letter;
        
        if (*fen == '/')
        {
            // every rank has to be complete
            if (file != 8 || ++rank > 7) return 0;
            file = 0;
        }
        
        else if (*fen >= '1' && *fen <= '8')
        {
            file += *fen - '0';
            if (file > 8) return 0;
        }
        
        else if ((letter = strchr(piece_letters, *fen)) != NULL)
        {
            if (file > 7) return 0;
            set_bit(new_bitboards[letter - piece_letters], rank * 8 + file);
            file++;
        }
        
        else return 0;
    }
    
    if (rank != 7 || file != 8) return 0;
    
    // both sides need exactly one king and can't have more than 16 pieces
    int white_pieces = 0, black_pieces = 0;
    
    for (int piece = P; piece <= K; piece++)
    {
        white_pieces += count_bits(new_bitboards[piece]);
        black_pieces += count_bits(new_bitboards[piece + p]);
    }
    
    if (count_bits(new_bitboards[K]) != 1 || count_bits(new_bitboards[k]) != 1 ||
        white_pieces > 16 || black_pieces > 16)
        return 0;
    
    // pawns can't stand on the first and the last ranks
    if ((new_bitboards[P] | new_bitboards[p]) & 0xff000000000000ffULL) return 0;
    
    // parse side to move
    while (*fen == ' ') fen++;
    
    if (*fen == 'w') new_side = white;
    else if (*fen == 'b') new_side = black;
    else return 0;
    
    fen++;
    if (*fen && *fen != ' ') return 0;
    while (*fen == ' ') fen++;
    
    // parse castling rights ("moves" starts the move list, not a FEN field)
    if (*fen && strncmp(fen, "moves", 5) != 0)
    {
        for (; *fen && *fen != ' '; fen++)
        {
            // ignore rights that king and rook placement contradicts
            switch (*fen)
            {
                case 'K': if (get_bit(new_bitboards[K], e1) && get_bit(new_bitboards[R], h1)) new_castle |= wk; break;
                case 'Q': if (get_bit(new_bitboards[K], e1) && get_bit(new_bitboards[R], a1)) new_castle |= wq; break;
                case 'k': if (get_bit(new_bitboards[k], e8) && get_bit(new_bitboards[r], h8)) new_castle |= bk; break;
                case 'q': if (get_bit(new_bitboards[k], e8) && get_bit(new_bitboards[r], a8)) new_castle |= bq; break;
                case '-': break;
                default: return 0;
            }
        }
        while (*fen == ' ') fen++;
        
        // parse enpassant square
        if (*fen && strncmp(fen, "moves", 5) != 0)
        {
            if (fen[0] >= 'a' && fen[0] <= 'h' && fen[1] == ((new_side == white) ? '6' : '3'))
                new_enpassant = (8 - (fen[1] - '0')) * 8 + (fen[0] - 'a');
            
            while (*fen && *fen != ' ') fen++;
            while (*fen == ' ') fen++;
            
            // parse fifty move rule counter
            if (*fen >= '0' && *fen <= '9')
            {
                new_fifty = atoi(fen);
                if (new_fifty < 0 || new_fifty > 100) new_fifty = 100;
            }
        }
    }
    
    // parse the number of the move
    while (*fen >= '0' && *fen <= '9') fen++;
    while (*fen == ' ') fen++;
    
    int new_game_ply = (*fen >= '1' && *fen <= '9') ? atoi(fen) : 1;
    new_game_ply = 2 * (((new_game_ply < 1 || new_game_ply > 10000) ? 1 : new_game_ply) - 1) + (new_side == black);
    
    // keep the current position in case the new one is illegal
    copy_board();
    
    memcpy(bitboards, new_bitboards, sizeof(bitboards));
    memset(occupancies, 0ULL, sizeof(occupancies));
    
    for (int piece = P; piece <= K; piece++)
    {
        occupancies[white] |= bitboards[piece];
        occupancies[black] |= bitboards[piece + p];
    }
    
    occupancies[both] = occupancies[white] | occupancies[black];
    
    // side to move can't be able to capture the king
    if (is_square_attacked(get_ls1b_index(bitboards[(new_side == white) ? k : K]), new_side))
    {
        take_back();
        return 0;
    }
    
    side = new_side;
    game_ply = new_game_ply;
    castle = new_castle;
    fifty = new_fifty;
    enpassant = no_sq;
    
    // enpassant square needs a pawn that has just passed it and a pawn to capture it
    if (new_enpassant != no_sq && !get_bit(occupancies[both], new_enpassant) &&
        get_bit(bitboards[(side == white) ? p : P], new_enpassant + ((side == white) ? 8 : -8)) &&
        is_enpassant_usable(new_enpassant, side))
        enpassant = new_enpassant;
    
    // init hash key
    hash_key = generate_hash_key();
    
    // no previous positions are known
    repetition_index = 0;
    memset(repetition_table, 0ULL, sizeof(repetition_table));
    
    return 1;
}

// print attacked squares
void print_attacked_squares(int side)
{
    printf("\n");
    
    // loop over board ranks
    for (int rank = 0; rank < 8; rank++)
    {
        // loop over board files
        for (int file = 0; file < 8; file++)
        {
            // init square
            int square = rank * 8 + file;
            
            // print ranks
            if (!file)
                printf("  %d ", 8 - rank);
            
            // check whether current square is attacked or not
            printf(" %d", is_square_attacked(square, side) ? 1 : 0);
        }
        
        // print new line every rank
        printf("\n");
    }
    
    // print files
    printf("\n     a b c d e f g h\n\n");
}

/*
          binary move bits                               hexidecimal constants
    
    0000 0000 0000 0000 0011 1111    source square       0x3f
    0000 0000 0000 1111 1100 0000    target square       0xfc0
    0000 0000 1111 0000 0000 0000    piece               0xf000
    0000 1111 0000 0000 0000 0000    promoted piece      0xf0000
    0001 0000 0000 0000 0000 0000    capture flag        0x100000
    0010 0000 0000 0000 0000 0000    double push flag    0x200000
    0100 0000 0000 0000 0000 0000    enpassant flag      0x400000
    1000 0000 0000 0000 0000 0000    castling flag       0x800000
*/

// encode move
#define encode_move(source, target, piece, promoted, capture, double, enpassant, castling) \
    (source) |          \
    (target << 6) |     \
    (piece << 12) |     \
    (promoted << 16) |  \
    (capture << 20) |   \
    (double << 21) |    \
    (enpassant << 22) | \
    (castling << 23)    \
    
// extract source square
#define get_move_source(move) (move & 0x3f)

// extract target square
#define get_move_target(move) ((move & 0xfc0) >> 6)

// extract piece
#define get_move_piece(move) ((move & 0xf000) >> 12)

// extract promoted piece
#define get_move_promoted(move) ((move & 0xf0000) >> 16)

// extract capture flag
#define get_move_capture(move) (move & 0x100000)

// extract double pawn push flag
#define get_move_double(move) (move & 0x200000)

// extract enpassant flag
#define get_move_enpassant(move) (move & 0x400000)

// extract castling flag
#define get_move_castling(move) (move & 0x800000)

// move list structure
typedef struct {
    // moves
    int moves[256];
    
    // move count
    int count;
} moves;

// add move to the move list
static inline void add_move(moves *move_list, int move)
{
    // strore move
    move_list->moves[move_list->count] = move;
    
    // increment move count
    move_list->count++;
}

// print move (for UCI purposes)
void print_move(int move)
{
    if (get_move_promoted(move))
        printf("%s%s%c", square_to_coordinates[get_move_source(move)],
                           square_to_coordinates[get_move_target(move)],
                           promoted_pieces[get_move_promoted(move)]);
    else
        printf("%s%s", square_to_coordinates[get_move_source(move)],
                           square_to_coordinates[get_move_target(move)]);
}


// print move list
void print_move_list(moves *move_list)
{
    // do nothing on empty move list
    if (!move_list->count)
    {
        printf("\n     No move in the move list!\n");
        return;
    }
    
    printf("\n     move    piece     capture   double    enpass    castling\n\n");
    
    // loop over moves within a move list
    for (int move_count = 0; move_count < move_list->count; move_count++)
    {
        // init move
        int move = move_list->moves[move_count];
        
        #ifdef WIN64
            // print move
            printf("      %s%s%c   %c         %d         %d         %d         %d\n", square_to_coordinates[get_move_source(move)],
                                                                                  square_to_coordinates[get_move_target(move)],
                                                                                  get_move_promoted(move) ? promoted_pieces[get_move_promoted(move)] : ' ',
                                                                                  ascii_pieces[get_move_piece(move)],
                                                                                  get_move_capture(move) ? 1 : 0,
                                                                                  get_move_double(move) ? 1 : 0,
                                                                                  get_move_enpassant(move) ? 1 : 0,
                                                                                  get_move_castling(move) ? 1 : 0);
        #else
            // print move
            printf("     %s%s%c   %s         %d         %d         %d         %d\n", square_to_coordinates[get_move_source(move)],
                                                                                  square_to_coordinates[get_move_target(move)],
                                                                                  get_move_promoted(move) ? promoted_pieces[get_move_promoted(move)] : ' ',
                                                                                  unicode_pieces[get_move_piece(move)],
                                                                                  get_move_capture(move) ? 1 : 0,
                                                                                  get_move_double(move) ? 1 : 0,
                                                                                  get_move_enpassant(move) ? 1 : 0,
                                                                                  get_move_castling(move) ? 1 : 0);
        #endif
        
    }
    
    // print total number of moves
    printf("\n\n     Total number of moves: %d\n\n", move_list->count);

}

// move types
enum { all_moves, only_captures };

/*
                           castling   move     in      in
                              right update     binary  decimal

 king & rooks didn't move:     1111 & 1111  =  1111    15

        white king  moved:     1111 & 1100  =  1100    12
  white king's rook moved:     1111 & 1110  =  1110    14
 white queen's rook moved:     1111 & 1101  =  1101    13
     
         black king moved:     1111 & 0011  =  1011    3
  black king's rook moved:     1111 & 1011  =  1011    11
 black queen's rook moved:     1111 & 0111  =  0111    7

*/

// castling rights update constants
const int castling_rights[64] = {
     7, 15, 15, 15,  3, 15, 15, 11,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    13, 15, 15, 15, 12, 15, 15, 14
};

// make move on chess board
static inline int make_move(int move, int move_flag)
{
    // quiet moves
    if (move_flag == all_moves)
    {
        // preserve board state
        copy_board();
        
        // parse move
        int source_square = get_move_source(move);
        int target_square = get_move_target(move);
        int piece = get_move_piece(move);
        int promoted_piece = get_move_promoted(move);
        int capture = get_move_capture(move);
        int double_push = get_move_double(move);
        int enpass = get_move_enpassant(move);
        int castling = get_move_castling(move);
        
        // move piece
        pop_bit(bitboards[piece], source_square);
        set_bit(bitboards[piece], target_square);
        
        // hash piece
        hash_key ^= piece_keys[piece][source_square]; // remove piece from source square in hash key
        hash_key ^= piece_keys[piece][target_square]; // set piece to the target square in hash key
        
        // increment fifty move rule counter
        fifty++;
        
        // if pawn moved
        if (piece == P || piece == p)
            // reset fifty move rule counter
            fifty = 0;
        
        // handling capture moves
        if (capture)
        {
            // reset fifty move rule counter
            fifty = 0;
            
            // pick up bitboard piece index ranges depending on side
            int start_piece, end_piece;
            
            // white to move
            if (side == white)
            {
                start_piece = p;
                end_piece = k;
            }
            
            // black to move
            else
            {
                start_piece = P;
                end_piece = K;
            }
            
            // loop over bitboards opposite to the current side to move
            for (int bb_piece = start_piece; bb_piece <= end_piece; bb_piece++)
            {
                // if there's a piece on the target square
                if (get_bit(bitboards[bb_piece], target_square))
                {
                    // remove it from corresponding bitboard
                    pop_bit(bitboards[bb_piece], target_square);
                    
                    // remove the piece from hash key
                    hash_key ^= piece_keys[bb_piece][target_square];
                    break;
                }
            }
        }
        
        // handle pawn promotions
        if (promoted_piece)
        {
            // white to move
            if (side == white)
            {
                // erase the pawn from the target square
                pop_bit(bitboards[P], target_square);
                
                // remove pawn from hash key
                hash_key ^= piece_keys[P][target_square];
            }
            
            // black to move
            else
            {
                // erase the pawn from the target square
                pop_bit(bitboards[p], target_square);
                
                // remove pawn from hash key
                hash_key ^= piece_keys[p][target_square];
            }
            
            // set up promoted piece on chess board
            set_bit(bitboards[promoted_piece], target_square);
            
            // add promoted piece into the hash key
            hash_key ^= piece_keys[promoted_piece][target_square];
        }
        
        // handle enpassant captures
        if (enpass)
        {
            // erase the pawn depending on side to move
            (side == white) ? pop_bit(bitboards[p], target_square + 8) :
                              pop_bit(bitboards[P], target_square - 8);
                              
            // white to move
            if (side == white)
            {
                // remove captured pawn
                pop_bit(bitboards[p], target_square + 8);
                
                // remove pawn from hash key
                hash_key ^= piece_keys[p][target_square + 8];
            }
            
            // black to move
            else
            {
                // remove captured pawn
                pop_bit(bitboards[P], target_square - 8);
                
                // remove pawn from hash key
                hash_key ^= piece_keys[P][target_square - 8];
            }
        }
        
        // hash enpassant if available (remove enpassant square from hash key )
        if (enpassant != no_sq) hash_key ^= enpassant_keys[enpassant];
        
        // reset enpassant square
        enpassant = no_sq;
        
        // handle double pawn push
        if (double_push)
        {
            // square behind the pawn
            int passed_square = (side == white) ? target_square + 8 : target_square - 8;
            
            // positions that differ only by an unusable enpassant square are the same
            if (is_enpassant_usable(passed_square, side ^ 1))
            {
                // set enpassant square
                enpassant = passed_square;
                
                // hash enpassant
                hash_key ^= enpassant_keys[passed_square];
            }
        }
        
        // handle castling moves
        if (castling)
        {
            // switch target square
            switch (target_square)
            {
                // white castles king side
                case (g1):
                    // move H rook
                    pop_bit(bitboards[R], h1);
                    set_bit(bitboards[R], f1);
                    
                    // hash rook
                    hash_key ^= piece_keys[R][h1];  // remove rook from h1 from hash key
                    hash_key ^= piece_keys[R][f1];  // put rook on f1 into a hash key
                    break;
                
                // white castles queen side
                case (c1):
                    // move A rook
                    pop_bit(bitboards[R], a1);
                    set_bit(bitboards[R], d1);
                    
                    // hash rook
                    hash_key ^= piece_keys[R][a1];  // remove rook from a1 from hash key
                    hash_key ^= piece_keys[R][d1];  // put rook on d1 into a hash key
                    break;
                
                // black castles king side
                case (g8):
                    // move H rook
                    pop_bit(bitboards[r], h8);
                    set_bit(bitboards[r], f8);
                    
                    // hash rook
                    hash_key ^= piece_keys[r][h8];  // remove rook from h8 from hash key
                    hash_key ^= piece_keys[r][f8];  // put rook on f8 into a hash key
                    break;
                
                // black castles queen side
                case (c8):
                    // move A rook
                    pop_bit(bitboards[r], a8);
                    set_bit(bitboards[r], d8);
                    
                    // hash rook
                    hash_key ^= piece_keys[r][a8];  // remove rook from a8 from hash key
                    hash_key ^= piece_keys[r][d8];  // put rook on d8 into a hash key
                    break;
            }
        }
        
        // hash castling
        hash_key ^= castle_keys[castle];
        
        // update castling rights
        castle &= castling_rights[source_square];
        castle &= castling_rights[target_square];

        // hash castling
        hash_key ^= castle_keys[castle];
        
        // reset occupancies
        memset(occupancies, 0ULL, 24);
        
        // loop over white pieces bitboards
        for (int bb_piece = P; bb_piece <= K; bb_piece++)
            // update white occupancies
            occupancies[white] |= bitboards[bb_piece];

        // loop over black pieces bitboards
        for (int bb_piece = p; bb_piece <= k; bb_piece++)
            // update black occupancies
            occupancies[black] |= bitboards[bb_piece];

        // update both sides occupancies
        occupancies[both] |= occupancies[white];
        occupancies[both] |= occupancies[black];
        
        // change side
        side ^= 1;
        
        // hash side
        hash_key ^= side_key;
        
        // make sure that king has not been exposed into a check
        if (is_square_attacked((side == white) ? get_ls1b_index(bitboards[k]) : get_ls1b_index(bitboards[K]), side))
        {
            // take move back
            take_back();
            
            // return illegal move
            return 0;
        }
        
        // otherwise
        else
            // return legal move
            return 1;
            
            
    }
    
    // capture moves
    else
    {
        // make sure move is the capture
        if (get_move_capture(move))
            return make_move(move, all_moves);
        
        // otherwise the move is not a capture
        else
            // don't make it
            return 0;
    }
}

// generate all moves
static inline void generate_moves(moves *move_list)
{
    // init move count
    move_list->count = 0;

    // define source & target squares
    int source_square, target_square;
    
    // define current piece's bitboard copy & it's attacks
    U64 bitboard, attacks;
    
    // loop over all the bitboards
    for (int piece = P; piece <= k; piece++)
    {
        // init piece bitboard copy
        bitboard = bitboards[piece];
        
        // generate white pawns & white king castling moves
        if (side == white)
        {
            // pick up white pawn bitboards index
            if (piece == P)
            {
                // loop over white pawns within white pawn bitboard
                while (bitboard)
                {
                    // init source square
                    source_square = get_ls1b_index(bitboard);
                    
                    // init target square
                    target_square = source_square - 8;
                    
                    // generate quiet pawn moves
                    if (!(target_square < a8) && !get_bit(occupancies[both], target_square))
                    {
                        // pawn promotion
                        if (source_square >= a7 && source_square <= h7)
                        {                            
                            add_move(move_list, encode_move(source_square, target_square, piece, Q, 0, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, R, 0, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, B, 0, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, N, 0, 0, 0, 0));
                        }
                        
                        else
                        {
                            // one square ahead pawn move
                            add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                            
                            // two squares ahead pawn move
                            if ((source_square >= a2 && source_square <= h2) && !get_bit(occupancies[both], target_square - 8))
                                add_move(move_list, encode_move(source_square, (target_square - 8), piece, 0, 0, 1, 0, 0));
                        }
                    }
                    
                    // init pawn attacks bitboard
                    attacks = pawn_attacks[side][source_square] & occupancies[black];
                    
                    // generate pawn captures
                    while (attacks)
                    {
                        // init target square
                        target_square = get_ls1b_index(attacks);
                        
                        // pawn promotion
                        if (source_square >= a7 && source_square <= h7)
                        {
                            add_move(move_list, encode_move(source_square, target_square, piece, Q, 1, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, R, 1, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, B, 1, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, N, 1, 0, 0, 0));
                        }
                        
                        else
                            // one square ahead pawn move
                            add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                        
                        // pop ls1b of the pawn attacks
                        pop_bit(attacks, target_square);
                    }
                    
                    // generate enpassant captures
                    if (enpassant != no_sq)
                    {
                        // lookup pawn attacks and bitwise AND with enpassant square (bit)
                        U64 enpassant_attacks = pawn_attacks[side][source_square] & (1ULL << enpassant);
                        
                        // make sure enpassant capture available
                        if (enpassant_attacks)
                        {
                            // init enpassant capture target square
                            int target_enpassant = get_ls1b_index(enpassant_attacks);
                            add_move(move_list, encode_move(source_square, target_enpassant, piece, 0, 1, 0, 1, 0));
                        }
                    }
                    
                    // pop ls1b from piece bitboard copy
                    pop_bit(bitboard, source_square);
                }
            }
            
            // castling moves
            if (piece == K)
            {
                // king side castling is available
                if (castle & wk)
                {
                    // make sure square between king and king's rook are empty
                    if (!get_bit(occupancies[both], f1) && !get_bit(occupancies[both], g1))
                    {
                        // make sure king and the f1 squares are not under attacks
                        if (!is_square_attacked(e1, black) && !is_square_attacked(f1, black))
                            add_move(move_list, encode_move(e1, g1, piece, 0, 0, 0, 0, 1));
                    }
                }
                
                // queen side castling is available
                if (castle & wq)
                {
                    // make sure square between king and queen's rook are empty
                    if (!get_bit(occupancies[both], d1) && !get_bit(occupancies[both], c1) && !get_bit(occupancies[both], b1))
                    {
                        // make sure king and the d1 squares are not under attacks
                        if (!is_square_attacked(e1, black) && !is_square_attacked(d1, black))
                            add_move(move_list, encode_move(e1, c1, piece, 0, 0, 0, 0, 1));
                    }
                }
            }
        }
        
        // generate black pawns & black king castling moves
        else
        {
            // pick up black pawn bitboards index
            if (piece == p)
            {
                // loop over white pawns within white pawn bitboard
                while (bitboard)
                {
                    // init source square
                    source_square = get_ls1b_index(bitboard);
                    
                    // init target square
                    target_square = source_square + 8;
                    
                    // generate quiet pawn moves
                    if (!(target_square > h1) && !get_bit(occupancies[both], target_square))
                    {
                        // pawn promotion
                        if (source_square >= a2 && source_square <= h2)
                        {
                            add_move(move_list, encode_move(source_square, target_square, piece, q, 0, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, r, 0, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, b, 0, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, n, 0, 0, 0, 0));
                        }
                        
                        else
                        {
                            // one square ahead pawn move
                            add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                            
                            // two squares ahead pawn move
                            if ((source_square >= a7 && source_square <= h7) && !get_bit(occupancies[both], target_square + 8))
                                add_move(move_list, encode_move(source_square, (target_square + 8), piece, 0, 0, 1, 0, 0));
                        }
                    }
                    
                    // init pawn attacks bitboard
                    attacks = pawn_attacks[side][source_square] & occupancies[white];
                    
                    // generate pawn captures
                    while (attacks)
                    {
                        // init target square
                        target_square = get_ls1b_index(attacks);
                        
                        // pawn promotion
                        if (source_square >= a2 && source_square <= h2)
                        {
                            add_move(move_list, encode_move(source_square, target_square, piece, q, 1, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, r, 1, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, b, 1, 0, 0, 0));
                            add_move(move_list, encode_move(source_square, target_square, piece, n, 1, 0, 0, 0));
                        }
                        
                        else
                            // one square ahead pawn move
                            add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                        
                        // pop ls1b of the pawn attacks
                        pop_bit(attacks, target_square);
                    }
                    
                    // generate enpassant captures
                    if (enpassant != no_sq)
                    {
                        // lookup pawn attacks and bitwise AND with enpassant square (bit)
                        U64 enpassant_attacks = pawn_attacks[side][source_square] & (1ULL << enpassant);
                        
                        // make sure enpassant capture available
                        if (enpassant_attacks)
                        {
                            // init enpassant capture target square
                            int target_enpassant = get_ls1b_index(enpassant_attacks);
                            add_move(move_list, encode_move(source_square, target_enpassant, piece, 0, 1, 0, 1, 0));
                        }
                    }
                    
                    // pop ls1b from piece bitboard copy
                    pop_bit(bitboard, source_square);
                }
            }
            
            // castling moves
            if (piece == k)
            {
                // king side castling is available
                if (castle & bk)
                {
                    // make sure square between king and king's rook are empty
                    if (!get_bit(occupancies[both], f8) && !get_bit(occupancies[both], g8))
                    {
                        // make sure king and the f8 squares are not under attacks
                        if (!is_square_attacked(e8, white) && !is_square_attacked(f8, white))
                            add_move(move_list, encode_move(e8, g8, piece, 0, 0, 0, 0, 1));
                    }
                }
                
                // queen side castling is available
                if (castle & bq)
                {
                    // make sure square between king and queen's rook are empty
                    if (!get_bit(occupancies[both], d8) && !get_bit(occupancies[both], c8) && !get_bit(occupancies[both], b8))
                    {
                        // make sure king and the d8 squares are not under attacks
                        if (!is_square_attacked(e8, white) && !is_square_attacked(d8, white))
                            add_move(move_list, encode_move(e8, c8, piece, 0, 0, 0, 0, 1));
                    }
                }
            }
        }
        
        // genarate knight moves
        if ((side == white) ? piece == N : piece == n)
        {
            // loop over source squares of piece bitboard copy
            while (bitboard)
            {
                // init source square
                source_square = get_ls1b_index(bitboard);
                
                // init piece attacks in order to get set of target squares
                attacks = knight_attacks[source_square] & ((side == white) ? ~occupancies[white] : ~occupancies[black]);
                
                // loop over target squares available from generated attacks
                while (attacks)
                {
                    // init target square
                    target_square = get_ls1b_index(attacks);    
                    
                    // quiet move
                    if (!get_bit(((side == white) ? occupancies[black] : occupancies[white]), target_square))
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                    
                    else
                        // capture move
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                    
                    // pop ls1b in current attacks set
                    pop_bit(attacks, target_square);
                }
                
                
                // pop ls1b of the current piece bitboard copy
                pop_bit(bitboard, source_square);
            }
        }
        
        // generate bishop moves
        if ((side == white) ? piece == B : piece == b)
        {
            // loop over source squares of piece bitboard copy
            while (bitboard)
            {
                // init source square
                source_square = get_ls1b_index(bitboard);
                
                // init piece attacks in order to get set of target squares
                attacks = get_bishop_attacks(source_square, occupancies[both]) & ((side == white) ? ~occupancies[white] : ~occupancies[black]);
                
                // loop over target squares available from generated attacks
                while (attacks)
                {
                    // init target square
                    target_square = get_ls1b_index(attacks);    
                    
                    // quiet move
                    if (!get_bit(((side == white) ? occupancies[black] : occupancies[white]), target_square))
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                    
                    else
                        // capture move
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                    
                    // pop ls1b in current attacks set
                    pop_bit(attacks, target_square);
                }
                
                
                // pop ls1b of the current piece bitboard copy
                pop_bit(bitboard, source_square);
            }
        }
        
        // generate rook moves
        if ((side == white) ? piece == R : piece == r)
        {
            // loop over source squares of piece bitboard copy
            while (bitboard)
            {
                // init source square
                source_square = get_ls1b_index(bitboard);
                
                // init piece attacks in order to get set of target squares
                attacks = get_rook_attacks(source_square, occupancies[both]) & ((side == white) ? ~occupancies[white] : ~occupancies[black]);
                
                // loop over target squares available from generated attacks
                while (attacks)
                {
                    // init target square
                    target_square = get_ls1b_index(attacks);    
                    
                    // quiet move
                    if (!get_bit(((side == white) ? occupancies[black] : occupancies[white]), target_square))
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                    
                    else
                        // capture move
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                    
                    // pop ls1b in current attacks set
                    pop_bit(attacks, target_square);
                }
                
                
                // pop ls1b of the current piece bitboard copy
                pop_bit(bitboard, source_square);
            }
        }
        
        // generate queen moves
        if ((side == white) ? piece == Q : piece == q)
        {
            // loop over source squares of piece bitboard copy
            while (bitboard)
            {
                // init source square
                source_square = get_ls1b_index(bitboard);
                
                // init piece attacks in order to get set of target squares
                attacks = get_queen_attacks(source_square, occupancies[both]) & ((side == white) ? ~occupancies[white] : ~occupancies[black]);
                
                // loop over target squares available from generated attacks
                while (attacks)
                {
                    // init target square
                    target_square = get_ls1b_index(attacks);    
                    
                    // quiet move
                    if (!get_bit(((side == white) ? occupancies[black] : occupancies[white]), target_square))
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                    
                    else
                        // capture move
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                    
                    // pop ls1b in current attacks set
                    pop_bit(attacks, target_square);
                }
                
                
                // pop ls1b of the current piece bitboard copy
                pop_bit(bitboard, source_square);
            }
        }

        // generate king moves
        if ((side == white) ? piece == K : piece == k)
        {
            // loop over source squares of piece bitboard copy
            while (bitboard)
            {
                // init source square
                source_square = get_ls1b_index(bitboard);
                
                // init piece attacks in order to get set of target squares
                attacks = king_attacks[source_square] & ((side == white) ? ~occupancies[white] : ~occupancies[black]);
                
                // loop over target squares available from generated attacks
                while (attacks)
                {
                    // init target square
                    target_square = get_ls1b_index(attacks);    
                    
                    // quiet move
                    if (!get_bit(((side == white) ? occupancies[black] : occupancies[white]), target_square))
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 0, 0, 0, 0));
                    
                    else
                        // capture move
                        add_move(move_list, encode_move(source_square, target_square, piece, 0, 1, 0, 0, 0));
                    
                    // pop ls1b in current attacks set
                    pop_bit(attacks, target_square);
                }

                // pop ls1b of the current piece bitboard copy
                pop_bit(bitboard, source_square);
            }
        }
    }
}


/**********************************\
 ==================================
 
               Perft
 
 ==================================
\**********************************/

// perft driver
static inline void perft_driver(int depth)
{
    // reccursion escape condition
    if (depth == 0)
    {
        // increment nodes count (count reached positions)
        nodes++;
        return;
    }
    
    // create move list instance
    moves move_list[1];
    
    // generate moves
    generate_moves(move_list);
    
        // loop over generated moves
    for (int move_count = 0; move_count < move_list->count; move_count++)
    {   
        // preserve board state
        copy_board();
        
        // make move
        if (!make_move(move_list->moves[move_count], all_moves))
            // skip to the next move
            continue;
        
        // call perft driver recursively
        perft_driver(depth - 1);
        
        // take back
        take_back();        
    }
}

// perft test
void perft_test(int depth)
{
    printf("\n     Performance test\n\n");
    
    // create move list instance
    moves move_list[1];
    
    // generate moves
    generate_moves(move_list);
    
    // init start time
    long long start = get_time_ms();
    
    // reset nodes counter
    nodes = 0;
    
    // loop over generated moves
    for (int move_count = 0; move_count < move_list->count; move_count++)
    {   
        // preserve board state
        copy_board();
        
        // make move
        if (!make_move(move_list->moves[move_count], all_moves))
            // skip to the next move
            continue;
        
        // cummulative nodes
        U64 cummulative_nodes = nodes;
        
        // call perft driver recursively
        perft_driver(depth - 1);
        
        // old nodes
        U64 old_nodes = nodes - cummulative_nodes;
        
        // take back
        take_back();
        
        // print move
        printf("     move: %s%s%c  nodes: %llu\n", square_to_coordinates[get_move_source(move_list->moves[move_count])],
                                                  square_to_coordinates[get_move_target(move_list->moves[move_count])],
                                                  get_move_promoted(move_list->moves[move_count]) ? promoted_pieces[get_move_promoted(move_list->moves[move_count])] : ' ',
                                                  old_nodes);
    }
    
    // print results
    printf("\n    Depth: %d\n", depth);
    printf("    Nodes: %llu\n", nodes);
    printf("     Time: %lld\n\n", get_time_ms() - start);
}


/**********************************\
 ==================================
 
             Evaluation
 
 ==================================
\**********************************/

static int evaluate_tce_nnue_backend(int *score)
{
    uint64_t pieces[12];

    if (!tceNnueLoaded)
        return 1;

    // the network counts squares from a1, the engine from a8
    for (int piece = P; piece <= k; piece++)
        pieces[piece] = __builtin_bswap64(bitboards[piece]);

    return tce_nnue_evaluate_board(pieces, side, score);
}

// keep static evaluation far away from the mate scores
#define eval_limit 30000

// material balance, used only when no network could be loaded
static int evaluate_material()
{
    static const int piece_values[5] = { 100, 320, 330, 500, 900 };
    int score = 0;
    
    for (int piece = P; piece <= Q; piece++)
        score += piece_values[piece] * (count_bits(bitboards[piece]) - count_bits(bitboards[piece + p]));
    
    return (side == white) ? score : -score;
}

// score of the position by the network, for the side to move
static int network_score()
{    
    int nnue_score;
    
    if (evalBackend == eval_backend_tce)
    {
        if (evaluate_tce_nnue_backend(&nnue_score) == 0)
            return nnue_score;
        
        if (!tceNnueFallbackWarned)
        {
            printf("info string TCE NNUE unavailable, falling back to Stockfish NNUE\n");
            fflush(stdout);
            tceNnueFallbackWarned = 1;
        }
    }
    
    // the units of Stockfish's network are a bit smaller than those of the search
    if (stockfishNnueLoaded)
        return sf_nnue_evaluate((const uint64_t *)bitboards, side, ply) * 9 / 10;
    
    return evaluate_material();
}

/*
    The search comes back to many positions, and a network needs much longer than a look into
    a table. An entry holds the upper 48 bits of the hash key and the score in the lower 16 bits.
    The place in the table gives the other bits of the key.
*/
#define eval_cache_bits 18
static U64 eval_cache[1 << eval_cache_bits];

// position evaluation
static inline int evaluate()
{
    U64 *entry = &eval_cache[hash_key & ((1 << eval_cache_bits) - 1)];
    int nnue_score;
    
    if ((*entry ^ hash_key) >> 16 == 0)
        nnue_score = (int16_t)(*entry & 0xffff);
    else
    {
        nnue_score = network_score();
        
        // a network must never report a mate
        if (nnue_score > eval_limit) nnue_score = eval_limit;
        if (nnue_score < -eval_limit) nnue_score = -eval_limit;
        
        *entry = (hash_key & ~0xffffULL) | (uint16_t)nnue_score;
    }

    /*
        We need to make sure that fifty rule move counter gives a penalty
        to the evaluation, otherwise it won't be capable of mating in
        simple endgames like KQK or KRK! This expression is used:
                        nnue_score * (100 - fifty) / 100
    */
    
    // get NNUE score (final score! No need to adjust by the side!)
    return (fifty < 100) ? nnue_score * (100 - fifty) / 100 : 0;
}


/**********************************\
 ==================================
 
               Search
 
 ==================================
\**********************************/

/* 
     These are the score bounds for the range of the mating scores
   [-infinity, -mate_value ... -mate_score, ... score ... mate_score ... mate_value, infinity]
*/
   
#define infinity 50000
#define mate_value 49000
#define mate_score 48000

// most valuable victim & less valuable attacker

/*
                          
    (Victims) Pawn Knight Bishop   Rook  Queen   King
  (Attackers)
        Pawn   105    205    305    405    505    605
      Knight   104    204    304    404    504    604
      Bishop   103    203    303    403    503    603
        Rook   102    202    302    402    502    602
       Queen   101    201    301    401    501    601
        King   100    200    300    400    500    600

*/

// MVV LVA [attacker][victim]
static int mvv_lva[12][12] = {
 	105, 205, 305, 405, 505, 605,  105, 205, 305, 405, 505, 605,
	104, 204, 304, 404, 504, 604,  104, 204, 304, 404, 504, 604,
	103, 203, 303, 403, 503, 603,  103, 203, 303, 403, 503, 603,
	102, 202, 302, 402, 502, 602,  102, 202, 302, 402, 502, 602,
	101, 201, 301, 401, 501, 601,  101, 201, 301, 401, 501, 601,
	100, 200, 300, 400, 500, 600,  100, 200, 300, 400, 500, 600,

	105, 205, 305, 405, 505, 605,  105, 205, 305, 405, 505, 605,
	104, 204, 304, 404, 504, 604,  104, 204, 304, 404, 504, 604,
	103, 203, 303, 403, 503, 603,  103, 203, 303, 403, 503, 603,
	102, 202, 302, 402, 502, 602,  102, 202, 302, 402, 502, 602,
	101, 201, 301, 401, 501, 601,  101, 201, 301, 401, 501, 601,
	100, 200, 300, 400, 500, 600,  100, 200, 300, 400, 500, 600
};

// max ply that we can reach within a search
#define max_ply 64

// killer moves [id][ply]
int killer_moves[2][max_ply + 1];

// history score limit (keeps history moves below killer moves)
#define max_history 7000

// history moves [piece][square]
int history_moves[12][64];

/*
      ================================
            Triangular PV table
      --------------------------------
        PV line: e2e4 e7e5 g1f3 b8c6
      ================================

           0    1    2    3    4    5
      
      0    m1   m2   m3   m4   m5   m6
      
      1    0    m2   m3   m4   m5   m6 
      
      2    0    0    m3   m4   m5   m6
      
      3    0    0    0    m4   m5   m6
       
      4    0    0    0    0    m5   m6
      
      5    0    0    0    0    0    m6
*/

// PV length [ply]
int pv_length[max_ply + 1];

// PV table [ply][ply]
int pv_table[max_ply + 1][max_ply + 1];

// follow PV & score PV move
int follow_pv, score_pv;


/**********************************\
 ==================================
 
        Transposition table
 
 ==================================
\**********************************/

// number hash table entries
int hash_entries = 0;

// no hash entry found constant
#define no_hash_entry 100000

// transposition table hash flags
#define hash_flag_exact 0
#define hash_flag_alpha 1
#define hash_flag_beta 2

// transposition table data structure
typedef struct {
    U64 hash_key;   // "almost" unique chess position identifier, mixed with the data below
    int depth;      // current search depth
    int flag;       // flag the type of node (fail-low/fail-high/PV) 
    int score;      // score (alpha/beta/PV)
    int best_move;
} tt;               // transposition table (TT aka hash table)

// define TT instance
tt *hash_table = NULL;

// bytes of the hash table if it's shared with helpers, otherwise 0
static size_t shared_hash_size = 0;

// Two searches can write to the same entry at once and leave a mix of both. The key is stored
// mixed with the data (XOR), so such an entry matches no position.
static inline U64 get_hash_signature(const tt *hash_entry)
{
    U64 data[2];
    memcpy(data, &hash_entry->depth, sizeof(data));
    return data[0] ^ data[1];
}

// free memory of the hash table
static void free_hash_table()
{
    #ifndef WIN64
    if (shared_hash_size)
        munmap(hash_table, shared_hash_size);
    else
    #endif
        free(hash_table);
    
    hash_table = NULL;
    shared_hash_size = 0;
}

// allocate memory for the hash table, helpers need to see it too
static void allocate_hash_table(size_t size)
{
    #ifndef WIN64
    if (threads > 1)
    {
        void *memory = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
        
        if (memory != MAP_FAILED)
        {
            hash_table = (tt *)memory;
            shared_hash_size = size;
        }
        return;
    }
    #endif
    
    hash_table = (tt *)malloc(size);
}

// clear TT (hash table)
void clear_hash_table()
{
    // init hash table entry pointer
    tt *hash_entry;

    // loop over TT elements
    for (hash_entry = hash_table; hash_entry < hash_table + hash_entries; hash_entry++)
    {
        // reset TT inner fields
        hash_entry->hash_key = 0;
        hash_entry->depth = 0;
        hash_entry->flag = 0;
        hash_entry->score = 0;
        hash_entry->best_move = 0;
    }
    
    // the scores may come from another network
    memset(eval_cache, 0, sizeof(eval_cache));
}

// dynamically allocate memory for hash table
void init_hash_table(int mb)
{
    // init hash size
    int hash_size = 0x100000 * mb;
    
    // init number of hash entries
    hash_entries =  hash_size / sizeof(tt);

    // free hash table if not empty
    if (hash_table != NULL)
        free_hash_table();
     
    // allocate memory
    allocate_hash_table(hash_entries * sizeof(tt));

    // if allocation has failed
    if (hash_table == NULL)
    {
        // there's nothing left to try
        if (mb < 2)
        {
            fprintf(stderr, "Couldn't allocate memory for hash table\n");
            exit(1);
        }
        
        printf("info string couldn't allocate hash table, trying %dMB\n", mb / 2);
        
        // try to allocate with half size
        init_hash_table(mb / 2);
    }
    
    // if allocation succeeded
    else
    {
        // clear hash table
        clear_hash_table();
        
        // printf("Hash table is initialied with %d entries\n", hash_entries);
    }
    
    
}

// read hash entry data
static inline int read_hash_entry(int alpha, int beta, int* best_move, int depth)
{
    // create a TT instance pointer to particular hash entry storing
    // the scoring data for the current board position if available
    // (a copy, because another search can change the entry at any time)
    tt entry = hash_table[hash_key % hash_entries];
    tt *hash_entry = &entry;
    
    // make sure we're dealing with the exact position we need
    if ((hash_entry->hash_key ^ get_hash_signature(hash_entry)) == hash_key)
    {
        // make sure that we match the exact depth our search is now at
        if (hash_entry->depth >= depth)
        {
            // extract stored score from TT entry
            int score = hash_entry->score;
            
            // retrieve score independent from the actual path
            // from root node (position) to current node (position)
            if (score < -mate_score) score += ply;
            if (score > mate_score) score -= ply;
        
            // match the exact (PV node) score 
            if (hash_entry->flag == hash_flag_exact)
                // return exact (PV node) score
                return score;
            
            // match alpha (fail-low node) score
            if ((hash_entry->flag == hash_flag_alpha) &&
                (score <= alpha))
                // return alpha (fail-low node) score
                return alpha;
            
            // match beta (fail-high node) score
            if ((hash_entry->flag == hash_flag_beta) &&
                (score >= beta))
                // return beta (fail-high node) score
                return beta;
        }
        
        // store best move
        *best_move = hash_entry->best_move;
    }
    
    // if hash entry doesn't exist
    return no_hash_entry;
}

// write hash entry data
static inline void write_hash_entry(int score, int best_move, int depth, int hash_flag)
{
    // create a TT instance pointer to particular hash entry storing
    // the scoring data for the current board position if available
    tt *hash_entry = &hash_table[hash_key % hash_entries];
    tt entry = *hash_entry;

    // store score independent from the actual path
    // from root node (position) to current node (position)
    if (score < -mate_score) score -= ply;
    if (score > mate_score) score += ply;

    // when no move was good enough, the best one of an earlier search is still a good first try
    if (!best_move && (entry.hash_key ^ get_hash_signature(&entry)) == hash_key) best_move = entry.best_move;

    // write hash entry data 
    entry.score = score;
    entry.flag = hash_flag;
    entry.depth = depth;
    entry.best_move = best_move;
    entry.hash_key = hash_key ^ get_hash_signature(&entry);
    *hash_entry = entry;
}

// enable PV move scoring
static inline void enable_pv_scoring(moves *move_list)
{
    // disable following PV
    follow_pv = 0;
    
    // loop over the moves within a move list
    for (int count = 0; count < move_list->count; count++)
    {
        // make sure we hit PV move
        if (pv_table[0][ply] == move_list->moves[count])
        {
            // enable move scoring
            score_pv = 1;
            
            // enable following PV
            follow_pv = 1;
        }
    }
}

/**********************************\
 ==================================
 
     Static exchange evaluation
 
 ==================================
\**********************************/

// piece values used to judge exchanges [piece]
static const int exchange_values[12] = { 100, 320, 330, 500, 900, 20000,
                                         100, 320, 330, 500, 900, 20000 };

// pieces of both sides attacking the square, with only occupied squares blocking
static inline U64 get_attackers(int square, U64 occupied)
{
    return ((pawn_attacks[black][square] & bitboards[P]) |
            (pawn_attacks[white][square] & bitboards[p]) |
            (knight_attacks[square] & (bitboards[N] | bitboards[n])) |
            (king_attacks[square] & (bitboards[K] | bitboards[k])) |
            (get_bishop_attacks(square, occupied) & (bitboards[B] | bitboards[b] | bitboards[Q] | bitboards[q])) |
            (get_rook_attacks(square, occupied) & (bitboards[R] | bitboards[r] | bitboards[Q] | bitboards[q])))
            & occupied;
}

// piece captured by the move (a pawn on enpassant)
static inline int get_captured_piece(int move)
{
    int first_piece = (side == white) ? p : P;
    
    for (int piece = first_piece; piece < first_piece + 6; piece++)
        if (get_bit(bitboards[piece], get_move_target(move)))
            return piece;
    
    return first_piece;
}

/*
    Material won (or lost, if negative) by a capture when both sides keep
    capturing on its target square with their least valuable piece, and
    either side may stop when going on would only lose more.
    
    Pins and recaptures with promotion are ignored.
*/
static int exchange_score(int move)
{
    int target = get_move_target(move);
    int promoted = get_move_promoted(move);
    int attacker = side ^ 1;
    U64 occupied = occupancies[both];
    
    // material balance after each capture, for the side that made it
    int gain[33], depth = 0;
    
    // piece standing on the target square, the next one to be captured
    int piece = promoted ? promoted : get_move_piece(move);
    
    gain[0] = exchange_values[get_captured_piece(move)];
    if (promoted) gain[0] += exchange_values[promoted] - exchange_values[P];
    
    // make the first capture
    pop_bit(occupied, get_move_source(move));
    if (get_move_enpassant(move)) pop_bit(occupied, target + ((side == white) ? 8 : -8));
    
    while (1)
    {
        // removed pieces open lines for the ones behind them
        U64 attackers = get_attackers(target, occupied);
        int first_piece = (attacker == white) ? P : p;
        int next_piece = -1;
        U64 candidates = 0;
        
        // find the least valuable attacker
        for (int bb_piece = first_piece; bb_piece < first_piece + 6; bb_piece++)
            if ((candidates = attackers & bitboards[bb_piece]))
            {
                next_piece = bb_piece;
                break;
            }
        
        if (next_piece == -1)
            break;
        
        // king can't capture a protected piece
        if ((next_piece == K || next_piece == k))
        {
            U64 defenders = 0;
            
            for (int bb_piece = 0; bb_piece < 6; bb_piece++)
                defenders |= bitboards[((attacker == white) ? p : P) + bb_piece];
            
            if (attackers & defenders) break;
        }
        
        depth++;
        gain[depth] = exchange_values[piece] - gain[depth - 1];
        
        piece = next_piece;
        pop_bit(occupied, get_ls1b_index(candidates));
        attacker ^= 1;
    }
    
    // go back through the captures, each side takes only if it's worth it
    while (depth)
    {
        if (gain[depth] > -gain[depth - 1]) gain[depth - 1] = -gain[depth];
        depth--;
    }
    
    return gain[0];
}

// value of the captured piece in the units of the evaluation, where a pawn counts about 240
static inline int get_captured_value(int move)
{
    return exchange_values[get_captured_piece(move)] * 5 / 2;
}

// capture loses material
static inline int is_losing_capture(int move)
{
    // capturing something at least as valuable can't lose
    if (exchange_values[get_captured_piece(move)] >= exchange_values[get_move_piece(move)])
        return 0;
    
    return exchange_score(move) < 0;
}

/*  =======================
         Move ordering
    =======================
    
    1. PV move
    2. Captures that don't lose material in MVV/LVA
    3. 1st killer move
    4. 2nd killer move
    5. History moves
    6. Unsorted moves
    7. Captures that lose material
*/

// score moves
static inline int score_move(int move)
{
    // if PV move scoring is allowed
    if (score_pv)
    {
        // make sure we are dealing with PV move
        if (pv_table[0][ply] == move)
        {
            // disable score PV flag
            score_pv = 0;
            
            // give PV move the highest score to search it first
            return 20000;
        }
    }
    
    // score capture move
    if (get_move_capture(move))
    {
        // score move by MVV LVA lookup [source piece][target piece]
        int score = mvv_lva[get_move_piece(move)][get_captured_piece(move)];
        
        // losing captures go after all the quiet moves
        return is_losing_capture(move) ? score - 10000 : score + 10000;
    }
    
    // score quiet move
    else
    {
        // score 1st killer move
        if (killer_moves[0][ply] == move)
            return 9000;
        
        // score 2nd killer move
        else if (killer_moves[1][ply] == move)
            return 8000;
        
        // score history move
        else
            return history_moves[get_move_piece(move)][get_move_target(move)];
    }
    
    return 0;
}

// sort moves in descending order
static inline int sort_moves(moves *move_list, int best_move)
{
    // move scores
    int move_scores[256];
    
    // score all the moves within a move list
    for (int count = 0; count < move_list->count; count++)
    {
        // if hash move available
        if (best_move == move_list->moves[count])
            // score move
            move_scores[count] = 30000;

        else
            // score move
            move_scores[count] = score_move(move_list->moves[count]);
    }
    
    // loop over current move within a move list
    for (int current_move = 0; current_move < move_list->count; current_move++)
    {
        // loop over next move within a move list
        for (int next_move = current_move + 1; next_move < move_list->count; next_move++)
        {
            // compare current and next move scores
            if (move_scores[current_move] < move_scores[next_move])
            {
                // swap scores
                int temp_score = move_scores[current_move];
                move_scores[current_move] = move_scores[next_move];
                move_scores[next_move] = temp_score;
                
                // swap moves
                int temp_move = move_list->moves[current_move];
                move_list->moves[current_move] = move_list->moves[next_move];
                move_list->moves[next_move] = temp_move;
            }
        }
    }

    return 0;
}

// print move scores
void print_move_scores(moves *move_list)
{
    printf("     Move scores:\n\n");
        
    // loop over moves within a move list
    for (int count = 0; count < move_list->count; count++)
    {
        printf("     move: ");
        print_move(move_list->moves[count]);
        printf(" score: %d\n", score_move(move_list->moves[count]));
    }
}

// position repetition detection
static inline int is_repetition()
{
    // loop over repetition indices range
    for (int index = 0; index < repetition_index; index++)
        // if we found the hash key same with a current
        if (repetition_table[index] == hash_key)
            // we found a repetition
            return 1;
    
    // if no repetition found
    return 0;
}

// is the king of the side to move attacked
static inline int is_king_in_check()
{
    return is_square_attacked(get_ls1b_index(bitboards[(side == white) ? K : k]), side ^ 1);
}

// quiescence search
static inline int quiescence(int alpha, int beta)
{
    // every 2047 nodes
    if((nodes & 2047 ) == 0)
        // "listen" to the GUI/user input
		communicate();
	
    // increment nodes count
    nodes++;

    // we are too deep, hence there's an overflow of arrays relying on max ply constant
    if (ply > max_ply - 1)
        // evaluate position
        return evaluate();

    // is king in check
    int in_check = is_king_in_check();
    
    // legal moves counter
    int legal_moves = 0;
    
    // evaluate position (in check the side to move can't just leave it as it is)
    int evaluation = in_check ? -infinity : evaluate();
    
    // fail-hard beta cutoff
    if (evaluation >= beta)
    {
        // node (position) fails high
        return beta;
    }
    
    // found a better move
    if (evaluation > alpha)
    {
        // PV node (position)
        alpha = evaluation;
    }
    
    // create move list instance
    moves move_list[1];
    
    // generate moves
    generate_moves(move_list);
    
    // keep only captures that don't lose material, in check every move may be the only escape
    int moves_kept = 0;
    
    for (int count = 0; count < move_list->count; count++)
        if (in_check || (get_move_capture(move_list->moves[count]) && !is_losing_capture(move_list->moves[count])))
            move_list->moves[moves_kept++] = move_list->moves[count];
    
    move_list->count = moves_kept;
    
    // sort moves
    sort_moves(move_list, 0);
    
    // loop over moves within a movelist
    for (int count = 0; count < move_list->count; count++)
    {
        // even with the captured piece for free the position would not be good enough
        if (!in_check && !get_move_promoted(move_list->moves[count]) &&
            evaluation + 250 + get_captured_value(move_list->moves[count]) <= alpha)
            continue;
        
        // preserve board state
        copy_board();
        
        // increment ply
        ply++;
        
        // increment repetition index & store hash key
        repetition_index++;
        repetition_table[repetition_index] = hash_key;

        
        // make sure to make only legal moves
        if (make_move(move_list->moves[count], in_check ? all_moves : only_captures) == 0)
        {
            // decrement ply
            ply--;
            
            // decrement repetition index
            repetition_index--;
            
            // skip to next move
            continue;
        }

        // increment legal moves
        legal_moves++;
        
        // score current move
        int score = -quiescence(-beta, -alpha);
        
        // decrement ply
        ply--;
        
        // decrement repetition index
        repetition_index--;

        // take move back
        take_back();
        
        // reutrn 0 if time is up
        if (stopped == 1) return 0;
        
        // found a better move
        if (score > alpha)
        {
            // PV node (position)
            alpha = score;
            
            // fail-hard beta cutoff
            if (score >= beta)
            {
                // node (position) fails high
                return beta;
            }
        }
    }
    
    // king is in check and there's no escape
    if (in_check && legal_moves == 0 && -mate_value + ply > alpha)
        // return mating score (assuming closest distance to mating position)
        return -mate_value + ply;
    
    // node (position) fails low
    return alpha;
}

// full depth moves counter
const int full_depth_moves = 4;

// depth limit to consider reduction
const int reduction_limit = 3;

// depth limit to skip quiet moves that look hopeless
const int quiet_pruning_limit = 5;

// how many plies less to search a late quiet move [depth][moves searched before it]
int late_move_reductions[max_ply + 1][64];

// init late move reductions
void init_late_move_reductions()
{
    // the deeper the search and the later the move, the less likely it is to matter
    for (int depth = 1; depth <= max_ply; depth++)
        for (int count = 1; count < 64; count++)
            late_move_reductions[depth][count] = (int)(0.75 + log(depth) * log(count) / 2.25);
}

// get reduction for a late quiet move (at least 1 ply)
static inline int get_late_move_reduction(int depth, int count, int pv_node, int is_killer, int history, int improving)
{
    // check extensions may exceed the table
    int reduction = late_move_reductions[(depth > max_ply) ? max_ply : depth][(count > 63) ? 63 : count];
    
    // the main line has to be exact, and killers were good moves in similar positions
    if (pv_node) reduction--;
    if (is_killer) reduction--;
    
    // up to 2 plies less for moves that did well elsewhere in this search, up to 2 more for bad ones
    reduction -= history / (max_history / 2);
    
    // a position that got worse needs a good move, late ones rarely are
    if (!improving) reduction++;
    
    // leave at least one ply before quiescence search
    if (reduction > depth - 2) reduction = depth - 2;
    
    return (reduction < 1) ? 1 : reduction;
}

/* A quiet move that is hardly worth a search near the leaves: enough better sorted moves
   failed already, or the position is so bad that a quiet move won't save it */
static inline int is_hopeless_quiet_move(int move, int depth, int moves_searched, int static_eval, int alpha, int improving)
{
    if (get_move_capture(move) || get_move_promoted(move)) return 0;
    
    int enough_moves = (3 + depth * depth) / (improving ? 1 : 2);
    
    return moves_searched >= enough_moves || static_eval + 100 + 90 * depth <= alpha;
}

// depth limit to skip moves that lose material
const int exchange_pruning_limit = 6;

// the move loses so much material that the few plies left won't bring it back
static inline int is_bad_exchange(int move, int depth)
{
    if (get_move_promoted(move)) return 0;
    
    // for a quiet move exchange_score() counts a captured pawn that is not there
    if (get_move_capture(move)) return exchange_score(move) < -60 * depth;
    
    return exchange_score(move) - exchange_values[P] < -50 * depth;
}

// how many plies less to search after passing: more in deep searches and in good positions
static inline int get_null_move_reduction(int depth, int static_eval, int beta)
{
    int extra = (static_eval - beta) / 300;
    int reduction = 3 + depth / 4 + ((extra > 2) ? 2 : extra);
    
    return (reduction > depth - 1) ? depth - 1 : reduction;
}

// first legal move of the side to move (0 on checkmate or stalemate)
static int first_legal_move()
{
    moves move_list[1];
    generate_moves(move_list);
    
    for (int count = 0; count < move_list->count; count++)
    {
        copy_board();
        
        if (make_move(move_list->moves[count], all_moves))
        {
            take_back();
            return move_list->moves[count];
        }
    }
    
    return 0;
}

// raise (bonus > 0) or lower (bonus < 0) the history score of a quiet move
static inline void add_history(int move, int bonus)
{
    int *history = &history_moves[get_move_piece(move)][get_move_target(move)];
    
    // the closer to the limit, the smaller the change, so scores stay within +-max_history
    *history += bonus - *history * abs(bonus) / max_history;
}

// side to move has something else than pawns and king
static inline int has_non_pawn_material()
{
    return (occupancies[side] & ~((side == white) ? (bitboards[P] | bitboards[K]) :
                                                    (bitboards[p] | bitboards[k]))) != 0;
}

// root moves that belong to a better line already, the search for the next line leaves them out
static int root_excluded[max_multi_pv];
static int root_excluded_count = 0;

static int is_excluded_at_root(int move)
{
    for (int count = 0; count < root_excluded_count; count++)
        if (root_excluded[count] == move) return 1;
    
    return 0;
}

// static evaluation at each ply of the current line, -infinity in check
static int static_evals[max_ply + 1];

// move that the search of this ply leaves out, to see how good the others are (0 if none)
static int excluded_moves[max_ply + 1];

// depth from which on the best move of the hash table is compared with all others
const int singular_depth = 7;

static inline int negamax(int alpha, int beta, int depth);

/*
    Singular extensions: a move that is much better than all others carries the whole line, so it gets
    one more ply. All other moves are searched less deeply, against a limit a bit below the score
    of the hash move. If they stay below it, the hash move is the only good one.
    
    Returns 1 for such a move and otherwise 0. "other_moves_fail_high" says that a second move is good
    enough for a cutoff too.
*/
static inline int get_singular_extension(int hash_move, int beta, int depth, int pv_node, int *other_moves_fail_high)
{
    tt entry = hash_table[hash_key % hash_entries];
    
    if ((entry.hash_key ^ get_hash_signature(&entry)) != hash_key || entry.best_move != hash_move ||
        entry.depth < depth - 3 || entry.flag == hash_flag_alpha || abs(entry.score) >= mate_score)
        return 0;
    
    int limit = entry.score - 4 * depth;
    
    // this search is not a part of the main line
    int old_follow_pv = follow_pv, old_score_pv = score_pv;
    follow_pv = 0;
    score_pv = 0;
    
    excluded_moves[ply] = hash_move;
    int score = negamax(limit - 1, limit, (depth - 1) / 2);
    excluded_moves[ply] = 0;
    
    follow_pv = old_follow_pv;
    score_pv = old_score_pv;
    pv_length[ply] = ply;
    
    if (score < limit) return 1;
    
    *other_moves_fail_high = !pv_node && limit >= beta;
    return 0;
}

// negamax alpha beta search
static inline int negamax(int alpha, int beta, int depth)
{
    // init PV length
    pv_length[ply] = ply;
    
    // variable to store current move's score (from the static evaluation perspective)
    int score;
    
    // best move (to store in TT)
    int best_move = 0;
    
    // define hash flag
    int hash_flag = hash_flag_alpha;
    
    // if position repetition occurs
    if (ply && is_repetition())
        // return draw score
        return 0;
    
    // fifty move rule draw, unless the last move delivered checkmate
    // (root position always needs a move)
    if (ply && fifty >= 100)
    {
        int king_square = get_ls1b_index(bitboards[(side == white) ? K : k]);
        
        if (is_square_attacked(king_square, side ^ 1) && !first_legal_move())
            return -mate_value + ply;
        
        return 0;
    }
    
    // a hack by Pedro Castro to figure out whether the current node is PV node or not 
    int pv_node = beta - alpha > 1;
    
    // the same position is searched without this move, and the result belongs to neither hash entry nor pruning
    int excluded_move = excluded_moves[ply];
    excluded_moves[ply] = 0;
    
    // read hash entry if we're not in a root ply and hash entry is available
    // and current node is not a PV node
    if (ply && (score = read_hash_entry(alpha, beta, &best_move, depth)) != no_hash_entry && pv_node == 0 && !excluded_move)
        // if the move has already been searched (hence has a value)
        // we just return the score for this move without searching it
        return score;
        
    // every 2047 nodes
    if((nodes & 2047 ) == 0)
        // "listen" to the GUI/user input
		communicate();

    // we are too deep, hence there's an overflow of arrays relying on max ply constant
    if (ply > max_ply - 1)
        // evaluate position
        return evaluate();
    
    // is king in check
    int in_check = is_king_in_check();
    
    // recursion escape condition (a check is answered first)
    if (depth == 0 && !in_check)
        // run quiescence search
        return quiescence(alpha, beta);
    
    // increment nodes count
    nodes++;
    
    // increase search depth if the king has been exposed into a check
    if (in_check) depth++;
    
    // legal moves counter
    int legal_moves = 0;
    
    // get static evaluation score
    int static_eval = in_check ? 0 : evaluate();
    static_evals[ply] = in_check ? -infinity : static_eval;
    
    // is the position better than before the last two moves
    int improving = !in_check && ply >= 2 && static_eval > static_evals[ply - 2];
    
    // evaluation pruning / static null move pruning
    if (depth <= 7 && !pv_node && !in_check && abs(beta) < mate_score)
    {
        // the position may lose that much in the plies left, a bit less if it is getting better
        int eval_margin = 110 * (depth - (improving && depth > 1));
        
        if (static_eval - eval_margin >= beta)
            return static_eval - eval_margin;
    }
    
    // null move pruning (in pawn endgames passing is often better than any move),
    // passing can only be good enough if the position is already
    if (depth >= 3 && !pv_node && !in_check && !excluded_move && ply && static_eval >= beta && has_non_pawn_material())
    {
        // preserve board state
        copy_board();
        
        // increment ply
        ply++;
        
        // increment repetition index & store hash key
        repetition_index++;
        repetition_table[repetition_index] = hash_key;
        
        // hash enpassant if available
        if (enpassant != no_sq) hash_key ^= enpassant_keys[enpassant];
        
        // reset enpassant capture square
        enpassant = no_sq;
        
        // switch the side, literally giving opponent an extra move to make
        side ^= 1;
        
        // hash the side
        hash_key ^= side_key;
                
        // search moves with reduced depth to find beta cutoffs
        score = -negamax(-beta, -beta + 1, depth - 1 - get_null_move_reduction(depth, static_eval, beta));

        // decrement ply
        ply--;
        
        // decrement repetition index
        repetition_index--;
            
        // restore board state
        take_back();

        // reutrn 0 if time is up
        if (stopped == 1) return 0;

        // fail-hard beta cutoff
        if (score >= beta)
            // node (position) fails high
            return beta;
    }
    
    // razoring
    if (!pv_node && !in_check && !excluded_move && depth <= 3)
    {
        // get static eval and add first bonus
        score = static_eval + 125;
        
        // define new score
        int new_score;
        
        // static evaluation indicates a fail-low node
        if (score < beta)
        {
            // on depth 1
            if (depth == 1)
            {
                // get quiscence score
                new_score = quiescence(alpha, beta);
                
                // return quiescence score if it's greater then static evaluation score
                return (new_score > score) ? new_score : score;
            }
            
            // add second bonus to static evaluation
            score += 175;
            
            // static evaluation indicates a fail-low node
            if (score < beta && depth <= 2)
            {
                // get quiscence score
                new_score = quiescence(alpha, beta);
                
                // quiescence score indicates fail-low node
                if (new_score < beta)
                    // return quiescence score if it's greater then static evaluation score
                    return (new_score > score) ? new_score : score;
            }
        }
	}
    
    // without a move to try first the search is slow, a shallower one finds such a move for the next time
    if (depth >= 4 && ply && !in_check && !best_move && !excluded_move) depth--;
    
    // create move list instance
    moves move_list[1];
    
    // generate moves
    generate_moves(move_list);
    
    // if we are now following PV line
    if (follow_pv)
        // enable PV move scoring
        enable_pv_scoring(move_list);
    
    // sort moves
    sort_moves(move_list, best_move);
    
    // number of moves searched in a move list
    int moves_searched = 0;
    
    // quiet moves searched so far
    int quiet_moves[256];
    int quiets_searched = 0;
    
    // loop over moves within a movelist
    for (int count = 0; count < move_list->count; count++)
    {
        // this move is the start of another line
        if (ply == 0 && root_excluded_count && is_excluded_at_root(move_list->moves[count]))
            continue;
        
        if (move_list->moves[count] == excluded_move)
            continue;
        
        // skip moves that lose material, unless everything else gets mated
        if (moves_searched && depth <= exchange_pruning_limit && !pv_node && !in_check && alpha > -mate_score &&
            is_bad_exchange(move_list->moves[count], depth))
            continue;
        
        // look closer at the best move of an earlier search if there is no other good one
        int extension = 0;
        
        if (ply && depth >= singular_depth && !excluded_move && move_list->moves[count] == best_move && ply < 2 * root_depth)
        {
            int other_moves_fail_high = 0;
            extension = get_singular_extension(best_move, beta, depth, pv_node, &other_moves_fail_high);
            
            // return 0 if time is up
            if (stopped == 1) return 0;
            
            if (other_moves_fail_high) return beta;
        }
        
        // nodes searched before this move
        U64 nodes_before = nodes;
        
        // preserve board state
        copy_board();
        
        // increment ply
        ply++;
        
        // increment repetition index & store hash key
        repetition_index++;
        repetition_table[repetition_index] = hash_key;
        
        // make sure to make only legal moves
        if (make_move(move_list->moves[count], all_moves) == 0)
        {
            // decrement ply
            ply--;
            
            // decrement repetition index
            repetition_index--;
            
            // skip to next move
            continue;
        }
        
        // increment legal moves
        legal_moves++;
        
        // skip hopeless quiet moves, unless they give check or everything else gets mated
        if (moves_searched && depth <= quiet_pruning_limit && !pv_node && !in_check && alpha > -mate_score &&
            is_hopeless_quiet_move(move_list->moves[count], depth, moves_searched, static_eval, alpha, improving) &&
            !is_square_attacked(get_ls1b_index(bitboards[(side == white) ? K : k]), side ^ 1))
        {
            // back to the position before the move
            ply--;
            repetition_index--;
            take_back();
            continue;
        }
        
        // full depth search
        if (moves_searched == 0)
            // do normal alpha beta search
            score = -negamax(-beta, -alpha, depth - 1 + extension);
        
        // late move reduction (LMR)
        else
        {
            // condition to consider LMR
            if(
                moves_searched >= full_depth_moves &&
                depth >= reduction_limit &&
                in_check == 0 && 
                get_move_capture(move_list->moves[count]) == 0 &&
                get_move_promoted(move_list->moves[count]) == 0
              )
            {
                // "ply" already belongs to the position after the move
                int is_killer = move_list->moves[count] == killer_moves[0][ply - 1] ||
                                move_list->moves[count] == killer_moves[1][ply - 1];
                
                int history = history_moves[get_move_piece(move_list->moves[count])][get_move_target(move_list->moves[count])];
                
                // search current move with reduced depth:
                score = -negamax(-alpha - 1, -alpha, depth - 1 - get_late_move_reduction(depth, moves_searched, pv_node, is_killer, history, improving));
            }
            
            // hack to ensure that full-depth search is done
            else score = alpha + 1;
            
            // principle variation search PVS
            if(score > alpha)
            {
             /* Once you've found a move with a score that is between alpha and beta,
                the rest of the moves are searched with the goal of proving that they are all bad.
                It's possible to do this a bit faster than a search that worries that one
                of the remaining moves might be good. */
                score = -negamax(-alpha - 1, -alpha, depth-1);
            
             /* If the algorithm finds out that it was wrong, and that one of the
                subsequent moves was better than the first PV move, it has to search again,
                in the normal alpha-beta manner.  This happens sometimes, and it's a waste of time,
                but generally not often enough to counteract the savings gained from doing the
                "bad move proof" search referred to earlier. */
                if((score > alpha) && (score < beta))
                 /* re-search the move that has failed to be proved to be bad
                    with normal alpha beta score bounds*/
                    score = -negamax(-beta, -alpha, depth-1);
            }
        }
        
        // decrement ply
        ply--;
        
        // decrement repetition index
        repetition_index--;

        // take move back
        take_back();
        
        // reutrn 0 if time is up
        if (stopped == 1)
            return 0;
        
        // increment the counter of moves searched so far
        moves_searched++;
        
        // found a better move
        if (score > alpha)
        {
            // switch hash flag from storing score for fail-low node
            // to the one storing score for PV node
            hash_flag = hash_flag_exact;
            
            // store best move (for TT)
            best_move = move_list->moves[count];
            
            // the time management wants to know how much work went into it
            if (ply == 0)
                root_best_nodes = nodes - nodes_before;
        
            // PV node (position)
            alpha = score;
            
            // write PV move
            pv_table[ply][ply] = move_list->moves[count];
            
            // loop over the next ply
            for (int next_ply = ply + 1; next_ply < pv_length[ply + 1]; next_ply++)
                // copy move from deeper ply into a current ply's line
                pv_table[ply][next_ply] = pv_table[ply + 1][next_ply];
            
            // adjust PV length
            pv_length[ply] = pv_length[ply + 1];
            
            // fail-hard beta cutoff
            if (score >= beta)
            {
                // store hash entry with the score equal to beta
                // (without some of its moves the root is another position)
                if (!excluded_move && (ply || root_excluded_count == 0))
                    write_hash_entry(beta, best_move, depth, hash_flag_beta);
            
                // on quiet moves
                if (get_move_capture(move_list->moves[count]) == 0)
                {
                    // store killer moves
                    killer_moves[1][ply] = killer_moves[0][ply];
                    killer_moves[0][ply] = move_list->moves[count];
                    
                    // this move was good, the quiet moves tried before it were not
                    int bonus = (depth < 20) ? depth * depth : 400;
                    add_history(move_list->moves[count], bonus);
                    
                    for (int quiet = 0; quiet < quiets_searched; quiet++)
                        add_history(quiet_moves[quiet], -bonus);
                }
                
                // node (position) fails high
                return beta;
            }            
        }
        
        // remember quiet moves, in case a later move turns out to be better
        if (get_move_capture(move_list->moves[count]) == 0)
            quiet_moves[quiets_searched++] = move_list->moves[count];
    }
    
    // the left out move is the only one
    if (excluded_move && legal_moves == 0)
        return alpha;
    
    // we don't have any legal moves to make in the current postion
    if (legal_moves == 0)
    {
        // king is in check
        if (in_check)
            // return mating score (assuming closest distance to mating position)
            return -mate_value + ply;
        
        // king is not in check
        else
            // return stalemate score
            return 0;
    }
    
    // store hash entry with the score equal to alpha
    if (!excluded_move && (ply || root_excluded_count == 0))
        write_hash_entry(alpha, best_move, depth, hash_flag);
    
    // node (position) fails low
    return alpha;
}

// number of legal moves in the current position
static int count_legal_moves()
{
    moves move_list[1];
    int legal_moves = 0;
    
    generate_moves(move_list);
    
    for (int count = 0; count < move_list->count; count++)
    {
        copy_board();
        
        if (make_move(move_list->moves[count], all_moves))
        {
            legal_moves++;
            take_back();
        }
    }
    
    return legal_moves;
}

// share of the planned time this move deserves, judged after a finished iteration
static double get_time_factor(int stable_iterations, int score_drop, double best_move_share)
{
    // a best move that keeps changing needs more time, one that never changes needs less
    static const double stability[] = { 1.6, 1.25, 1.0, 0.85, 0.75 };
    double factor = stability[stable_iterations < 4 ? stable_iterations : 4];
    
    // the position got worse than it looked: search for something better
    if (score_drop > 0)
        factor *= 1.0 + (score_drop < 60 ? score_drop : 60) / 100.0;
    
    // little work on the other moves means that they were refuted quickly
    return factor * (1.6 - best_move_share);
}

// a random number (splitmix64), another one in every game
static U64 next_random_number()
{
    static U64 state = 0;
    
    if (state == 0)
        state = (U64)get_time_ms() * 0x9e3779b97f4a7c15ULL ^ (U64)(size_t)&state;
    
    U64 number = (state += 0x9e3779b97f4a7c15ULL);
    number = (number ^ (number >> 30)) * 0xbf58476d1ce4e5b9ULL;
    number = (number ^ (number >> 27)) * 0x94d049bb133111ebULL;
    return number ^ (number >> 31);
}

/* Play one of the moves that are nearly as good as the best one, each with the same chance.
   The moves are tried in a random order until one of them is good enough. */
static int choose_nearly_best_move(int best_move, int best_score, int depth)
{
    // least score that is good enough
    int wanted = best_score - variety;
    moves move_list[1];
    
    generate_moves(move_list);
    
    // new killers and history would do no harm, but following the old PV would
    follow_pv = 0;
    score_pv = 0;
    
    for (int count = 0; count < move_list->count; count++)
    {
        int other = count + (int)(next_random_number() % (U64)(move_list->count - count));
        int move = move_list->moves[other];
        move_list->moves[other] = move_list->moves[count];
        
        if (move == best_move) return best_move;
        
        copy_board();
        ply++;
        repetition_index++;
        repetition_table[repetition_index] = hash_key;
        
        int legal = make_move(move, all_moves);
        int score = legal ? -negamax(-wanted, -wanted + 1, depth - 1) : -infinity;
        
        ply--;
        repetition_index--;
        if (legal) take_back();
        
        // out of time
        if (stopped) return best_move;
        
        if (score >= wanted) return move;
    }
    
    return best_move;
}

// one of the best moves with its score, window for the next iteration and PV
typedef struct {
    int score;
    int alpha;
    int beta;
    int length;
    int moves[max_ply + 1];
} pv_line;

static void save_line(pv_line *line, int score)
{
    line->score = score;
    line->alpha = score - 50;
    line->beta = score + 50;
    line->length = pv_length[0];
    memcpy(line->moves, pv_table[0], sizeof(line->moves));
}

static void restore_line(const pv_line *line)
{
    pv_length[0] = line->length;
    memcpy(pv_table[0], line->moves, sizeof(line->moves));
}

/* The network and the search count in the units of an older Stockfish, where a pawn is worth
   about 240. People and chess apps expect today's Stockfish scale, where it is 100. */
#define search_units_per_pawn 240

static int to_centipawns(int score)
{
    int half = search_units_per_pawn / 2;
    return (score * 100 + (score < 0 ? -half : half)) / search_units_per_pawn;
}

// UCI info about a line, the number of the line is left out when there's only one
static void print_line(const pv_line *line, int number, int depth, long long time)
{
    int score = line->score;
    
    if (score > -mate_value && score < -mate_score)
        printf("info score mate %d ", -(score + mate_value) / 2);
    else if (score > mate_score && score < mate_value)
        printf("info score mate %d ", (mate_value - score) / 2 + 1);
    else
        printf("info score cp %d ", to_centipawns(score));
    
    printf("depth %d ", depth);
    if (number) printf("multipv %d ", number);
    printf("nodes %llu time %lld pv ", get_all_nodes(), time);
    
    for (int count = 0; count < line->length; count++)
    {
        print_move(line->moves[count]);
        printf(" ");
    }
    
    printf("\n");
}

#ifndef WIN64
static pid_t helper_processes[max_threads];

// search the current position deeper and deeper until the main process stops this helper
static void run_helper(int depth)
{
    static pv_line line;
    
    line.length = 0;
    line.alpha = -infinity;
    line.beta = infinity;
    
    // every other helper is one ply ahead, so that they don't all do the same at the same time
    for (int current_depth = 1 + helper_number % 2; current_depth <= depth; current_depth++)
    {
        root_depth = current_depth;
        follow_pv = 1;
        
        int score = negamax(line.alpha, line.beta, current_depth);
        
        // outside of the window, so search again with a full one
        if (score <= line.alpha || score >= line.beta)
        {
            follow_pv = 1;
            score = negamax(-infinity, infinity, current_depth);
        }
        
        save_line(&line, score);
    }
    
    helper_nodes[helper_number] = nodes;
    _exit(0);
}
#endif

// start the helpers of the main search, they begin with a copy of everything it knows
static void start_helpers(int depth)
{
    #ifndef WIN64
    if (threads < 2 || helper_nodes == NULL || !shared_hash_size)
        return;
    
    main_process = getpid();
    
    for (int helper = 1; helper < threads; helper++)
    {
        helper_nodes[helper] = 0;
        pid_t process = fork();
        
        if (process == 0)
        {
            helper_number = helper;
            
            // a message of a helper could land in the middle of a line of the main process
            int nowhere = open("/dev/null", O_WRONLY);
            if (nowhere < 0 || dup2(nowhere, fileno(stdout)) < 0) _exit(1);
            
            // other programs on the computer go first
            if (nice(5) < 0) errno = 0;
            run_helper(depth);
        }
        
        // the search works with fewer helpers too
        if (process < 0)
        {
            printf("info string couldn't start more than %d threads\n", helper);
            break;
        }
        
        helper_processes[helper] = process;
        helpers_count = helper;
    }
    #endif
}

// stop all helpers
static void stop_helpers()
{
    #ifndef WIN64
    for (int helper = 1; helper <= helpers_count; helper++)
        kill(helper_processes[helper], SIGKILL);
    
    for (int helper = 1; helper <= helpers_count; helper++)
        while (waitpid(helper_processes[helper], NULL, 0) < 0 && errno == EINTR);
    
    helpers_count = 0;
    #endif
}

// set the number of threads, the hash table has to move into memory that all of them share
static void set_threads(int count, int hash_mb)
{
    if (count < 1) count = 1;
    if (count > max_threads) count = max_threads;
    
    #ifdef WIN64
    if (count > 1) printf("info string this system allows only one thread\n");
    #else
    int cores = sysconf(_SC_NPROCESSORS_ONLN);
    if (cores > 0 && count > cores)
    {
        count = cores;
        printf("info string this computer has %d cores, using %d threads\n", cores, count);
    }
    
    if (count > 1 && helper_nodes == NULL)
    {
        void *memory = mmap(NULL, max_threads * sizeof(U64), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
        
        if (memory == MAP_FAILED)
        {
            printf("info string couldn't share memory between threads\n");
            return;
        }
        helper_nodes = (volatile U64 *)memory;
    }
    
    int was_shared = threads > 1;
    threads = count;
    
    if (was_shared != (threads > 1))
        init_hash_table(hash_mb);
    #endif
}

// search position for the best move, "varied" allows a move that is nearly as good
void search_position(int depth, int varied)
{
    // search start time
    long long start = get_time_ms();

    // define best score variable
    int score = 0;
    
    // reset nodes counter
    nodes = 0;
    
    // reset "time is up" flag
    stopped = 0;
    
    // reset follow PV flags
    follow_pv = 0;
    score_pv = 0;
    
    // good moves of the last search are a good first guess, but count only half
    for (int piece = P; piece <= k; piece++)
        for (int square = 0; square < 64; square++)
            history_moves[piece][square] /= 2;
    
    // clear helper data structures for search
    memset(killer_moves, 0, sizeof(killer_moves));
    memset(pv_table, 0, sizeof(pv_table));
    memset(pv_length, 0, sizeof(pv_length));
    
    // the best moves, each with its own line
    static pv_line lines[max_multi_pv];
    int legal_moves = count_legal_moves();
    int lines_count = (multi_pv < legal_moves) ? multi_pv : legal_moves;
    if (lines_count < 1) lines_count = 1;
    
    // define initial alpha beta bounds
    for (int line = 0; line < lines_count; line++)
    {
        lines[line].length = 0;
        lines[line].moves[0] = 0;
        lines[line].alpha = -infinity;
        lines[line].beta = infinity;
    }
    
    root_excluded_count = 0;
    
    // what the time management remembers of the iterations before
    int last_best_move = 0;
    int last_score = 0;
    int stable_iterations = 0;
    int finished_depth = 0;
    int finished_score = 0;
    
    // a forced move needs no thinking
    if (softtime && legal_moves == 1)
        depth = 1;
    
    else
        start_helpers(depth);
 
    // iterative deepening
    for (int current_depth = 1; current_depth <= depth; current_depth++)
    {
        // if time is up
        if (stopped == 1)
			// stop calculating and return best move so far 
			break;
		// *** check time control ***
        if (timeset && current_depth > 1 && get_time_ms() >= stoptime) {
            stopped = 1;
            break;
        }
        
        // let communicate() know which iteration is running
        root_depth = current_depth;
        
        // nodes spent before this iteration
        U64 nodes_before = nodes;
        double best_move_share = 0;
        root_best_nodes = 0;
        
        for (int line = 0; line < lines_count; line++)
        {
            int alpha = lines[line].alpha;
            int beta = lines[line].beta;
            
            // each line starts from its own PV
            if (lines_count > 1 && lines[line].length)
                restore_line(&lines[line]);
            
            while (1)
            {
                // enable follow PV flag
                follow_pv = 1;
                
                // find best move within a given position
                score = negamax(alpha, beta, current_depth);
                
                // search was interrupted, or the score is within the window
                if (stopped || (score > alpha && score < beta))
                    break;
                
                // full window can't be widened any further
                if (alpha == -infinity && beta == infinity)
                    break;
                
                // we fell outside the window, so try again with a full-width window (and the same depth)
                alpha = -infinity;
                beta = infinity;
            }
            
            // score of an unfinished iteration means nothing
            if (stopped)
            {
                // but the best line of this iteration is finished
                if (line > 0) restore_line(&lines[0]);
                break;
            }
            
            save_line(&lines[line], score);
            
            if (line == 0)
                best_move_share = (double)root_best_nodes / (nodes - nodes_before + 1);
            
            // the next lines have to begin with another move
            root_excluded[root_excluded_count++] = pv_table[0][0];
        }
        
        root_excluded_count = 0;
        
        if (stopped)
            break;
        
        // a later line can turn out to be better (insertion sort, equal ones keep their order)
        for (int count = 1; count < lines_count; count++)
            for (int line = count; line > 0 && lines[line].score > lines[line - 1].score; line--)
            {
                pv_line better = lines[line];
                lines[line] = lines[line - 1];
                lines[line - 1] = better;
            }
        
        if (lines_count > 1)
            restore_line(&lines[0]);
        
        score = lines[0].score;
        
        for (int line = 0; line < lines_count; line++)
            if (lines[line].length)
                print_line(&lines[line], (lines_count > 1) ? line + 1 : 0, current_depth, get_time_ms() - start);
        
        finished_depth = current_depth;
        finished_score = score;
        
        // playing on the clock: is another iteration worth its time?
        if (softtime && current_depth > 1)
        {
            stable_iterations = (pv_table[0][0] == last_best_move) ? stable_iterations + 1 : 0;
            
            double factor = get_time_factor(stable_iterations, last_score - score, best_move_share);
            
            if (get_time_ms() - starttime >= softtime * factor)
                break;
        }
        
        last_best_move = pv_table[0][0];
        last_score = score;
    }

    stop_helpers();

    // "go infinite" ends only on "stop", even if there's nothing left to search
    while (infinite && !stopped)
    {
        read_input();
        if (!stopped) fill_input_buffer();
    }

    // best move, or any legal one if the very first iteration was interrupted
    int best_move = pv_table[0][0] ? pv_table[0][0] : first_legal_move();

    // in the opening something else than the best move is fine too, unless the game is decided
    if (varied && variety && !stopped && game_ply < 2 * variety_moves && finished_depth > 1 &&
        abs(finished_score) < mate_score)
    {
        // it gets less than half of the time that the search took
        long long now = get_time_ms(), limit = now + (now - start) * 2 / 5 + 1;
        
        if (!timeset || limit < stoptime) stoptime = limit;
        timeset = 1;
        
        int chosen_move = choose_nearly_best_move(best_move, finished_score, finished_depth);
        if (chosen_move != best_move) printf("info string not the best move, for variety\n");
        best_move = chosen_move;
    }

    // print best move
    printf("bestmove ");
    
    if (best_move)
        print_move(best_move);
    
    else
        // checkmate or stalemate on the board
        printf("(none)");
    
    printf("\n");
}

/**********************************\
 ==================================
 
              UCI commands
                
 ==================================
\**********************************/

// parse user/GUI move string input (e.g. "e7e8q")
int parse_move(char *move_string)
{
    // too short to be a move
    if (strlen(move_string) < 4) return 0;
    
    // create move list instance
    moves move_list[1];
    
    // generate moves
    generate_moves(move_list);
    
    // parse source square
    int source_square = (move_string[0] - 'a') + (8 - (move_string[1] - '0')) * 8;
    
    // parse target square
    int target_square = (move_string[2] - 'a') + (8 - (move_string[3] - '0')) * 8;
    
    // loop over the moves within a move list
    for (int move_count = 0; move_count < move_list->count; move_count++)
    {
        // init move
        int move = move_list->moves[move_count];
        
        // make sure source & target squares are available within the generated move
        if (source_square == get_move_source(move) && target_square == get_move_target(move))
        {
            // init promoted piece
            int promoted_piece = get_move_promoted(move);
            
            // promoted piece is available
            if (promoted_piece)
            {
                // promoted to queen
                if ((promoted_piece == Q || promoted_piece == q) && move_string[4] == 'q')
                    // return legal move
                    return move;
                
                // promoted to rook
                else if ((promoted_piece == R || promoted_piece == r) && move_string[4] == 'r')
                    // return legal move
                    return move;
                
                // promoted to bishop
                else if ((promoted_piece == B || promoted_piece == b) && move_string[4] == 'b')
                    // return legal move
                    return move;
                
                // promoted to knight
                else if ((promoted_piece == N || promoted_piece == n) && move_string[4] == 'n')
                    // return legal move
                    return move;
                
                // continue the loop on possible wrong promotions (e.g. "e7e8f")
                continue;
            }
            
            // return legal move
            return move;
        }
    }
    
    // return illegal move
    return 0;
}



// parse UCI "position" command
void parse_position(char *command)
{
    // shift pointer to the right where next token begins
    command += 8;
    
    // init pointer to the current character in the command string
    char *current_char = command;
    
    // skip extra spaces
    while (*command == ' ') command++;
    
    // parse UCI "startpos" command
    if (strncmp(command, "startpos", 8) == 0)
        // init chess board with start position
        parse_fen(start_position);
    
    // parse UCI "fen" command 
    else
    {
        // make sure "fen" command is available within command string
        current_char = strstr(command, "fen");
        
        // if no "fen" command is available within command string
        if (current_char == NULL)
            // init chess board with start position
            parse_fen(start_position);
            
        // found "fen" substring
        else
        {
            // shift pointer to the right where next token begins
            current_char += 3;
            
            // init chess board with position from FEN string
            if (!parse_fen(current_char))
            {
                // keep the previous position
                printf("info string invalid FEN ignored:%s\n", current_char);
                return;
            }
        }
    }
    
    // parse moves after position
    current_char = strstr(command, "moves");
    
    // moves available
    if (current_char != NULL)
    {
        // shift pointer to the right where next token begins
        current_char += 5;
        
        // loop over moves within a move string
        while(*current_char)
        {
            // skip spaces between moves
            if (*current_char == ' ')
            {
                current_char++;
                continue;
            }
            
            // key of the position before the move
            U64 previous_key = hash_key;
            
            // parse next move
            int move = parse_move(current_char);
            
            // make move on the chess board
            if (move == 0 || !make_move(move, all_moves))
            {
                printf("info string illegal move ignored: %s\n", current_char);
                break;
            }
            
            game_ply++;
            
            // positions before an irreversible move can't be repeated
            if (fifty == 0)
                repetition_index = 0;
            
            else
            {
                // drop the oldest positions to leave enough room for the search
                if (repetition_index >= repetition_table_size / 2)
                {
                    int dropped = repetition_table_size / 4;
                    memmove(repetition_table + 1, repetition_table + 1 + dropped,
                            (repetition_index - dropped) * sizeof(U64));
                    repetition_index -= dropped;
                }
                
                // write hash key into a repetition table
                repetition_index++;
                repetition_table[repetition_index] = previous_key;
            }
            
            // move current character pointer to the end of current move
            while (*current_char && *current_char != ' ') current_char++;
        }        
    }
    
    // print board
    // print_board();
}

// reset time control variables
void reset_time_control()
{
    // reset timing
    infinite = 0;
    open_ended = 0;
    node_limit = 0;
    movestogo = default_moves_to_go;
    movetime = -1;
    ttime = -1;
    inc = 0;
    starttime = 0;
    stoptime = 0;
    timeset = 0;
    softtime = 0;
    stopped = 0;
}

// key of the current position in an opening book, also writes the pieces the way the book wants them
static U64 get_book_key(char pieces[64])
{
    static const char piece_letters[] = "PNBRQKpnbrqk";
    int castling = 0, en_passant_file = -1;
    
    memset(pieces, 0, 64);
    
    for (int piece = P; piece <= k; piece++)
        for (U64 bitboard = bitboards[piece]; bitboard; bitboard &= bitboard - 1)
            // squares of the engine start at a8, those of the book at a1
            pieces[get_ls1b_index(bitboard) ^ 56] = piece_letters[piece];
    
    if (castle & wk) castling |= book_white_king_side;
    if (castle & wq) castling |= book_white_queen_side;
    if (castle & bk) castling |= book_black_king_side;
    if (castle & bq) castling |= book_black_queen_side;
    
    // the book knows an en passant square only with a pawn next to it that could capture
    if (enpassant != no_sq && (pawn_attacks[side ^ 1][enpassant] & bitboards[(side == white) ? P : p]))
        en_passant_file = enpassant % 8;
    
    return book_key(pieces, castling, en_passant_file, side == white);
}

// find a move for the current position in the opening book, returns 0 if there is none
static int find_book_move()
{
    char pieces[64], text[6];
    
    if (!book_choose(get_book_key(pieces), pieces, next_random_number(), text))
        return 0;
    
    int move = parse_move(text), legal = 0;
    
    // a book can hold nonsense
    if (move)
    {
        copy_board();
        if ((legal = make_move(move, all_moves))) take_back();
    }
    
    return legal ? move : 0;
}

// find a "go" parameter, returns pointer to the text after it (NULL if it's missing)
static char *find_go_parameter(char *command, const char *name)
{
    size_t length = strlen(name);
    
    while ((command = strchr(command, ' ')) != NULL)
    {
        while (*command == ' ') command++;
        
        // match the whole word only
        if (strncmp(command, name, length) == 0 && (command[length] == ' ' || command[length] == '\0'))
            return command + length;
    }
    
    return NULL;
}

// plan the time for one move from the time left on the clock (ms)
static void set_clock_time(int time_left, int move_overhead)
{
    // the increment is added after the move, so it can't be spent in advance
    int usable = time_left - move_overhead;
    
    // number of moves the time has to last for
    int moves_left = movestogo < 1 ? default_moves_to_go : movestogo;
    
    // planned time, and the most a difficult move may take
    double planned = (double)usable / moves_left + inc * 0.8;
    double most = moves_left == 1 ? usable : usable * 0.4;
    
    ttime = planned * 4.0 < most ? planned * 4.0 : most;
    
    // an iteration takes about as long as all before it, so stop well before the planned time is over
    softtime = planned * 0.6 < ttime ? planned * 0.6 : ttime;
    if (softtime < 1) softtime = 1;
}

// parse UCI command "go"
void parse_go(char *command)
{
    // time reserved for GUI and operating system delays (ms)
    const int move_overhead = 50;
    
    // a game is played on the clock, everything else is analysis and needs a real search
    // ("game" is not a part of UCI, "toto play" says so with it)
    int playing = find_go_parameter(command, "game") ||
        (find_go_parameter(command, (side == white) ? "wtime" : "btime") && !find_go_parameter(command, "infinite"));
    
    if (playing && own_book)
    {
        int move = find_book_move();
        
        if (move)
        {
            printf("info string book move\nbestmove ");
            print_move(move);
            printf("\n");
            return;
        }
    }
    
    // reset time control
    reset_time_control();
    
    // init start time
    starttime = get_time_ms();
    
    // init search depth
    int depth = -1;
    
    // init argument
    char *argument = NULL;
    
    // count leaf nodes instead of searching
    if ((argument = find_go_parameter(command, "perft")))
    {
        int perft_depth = atoi(argument);
        if (perft_depth > 0) perft_test(perft_depth);
        return;
    }

    // infinite search
    if (find_go_parameter(command, "infinite"))
        infinite = 1;

    // match UCI "winc" & "binc" commands
    if ((argument = find_go_parameter(command, (side == white) ? "winc" : "binc")))
        inc = atoi(argument);

    // match UCI "movestogo" command
    if ((argument = find_go_parameter(command, "movestogo")))
        movestogo = atoi(argument);

    // match UCI "nodes" command
    if ((argument = find_go_parameter(command, "nodes")))
        node_limit = strtoull(argument, NULL, 10);

    // match UCI "depth" command
    if ((argument = find_go_parameter(command, "depth")))
        depth = atoi(argument);

    // match UCI "movetime" command
    if ((argument = find_go_parameter(command, "movetime")))
    {
        // flag we're playing with time control
        timeset = 1;
        movetime = atoi(argument);
        
        // lag compensation
        ttime = (movetime > 2 * move_overhead) ? movetime - move_overhead : movetime / 2;
    }
    
    // match UCI "wtime" & "btime" commands
    else if ((argument = find_go_parameter(command, (side == white) ? "wtime" : "btime")))
    {
        // flag we're playing with time control
        timeset = 1;
        
        set_clock_time(atoi(argument), move_overhead);
    }
    
    if (timeset)
    {
        if (ttime < 1) ttime = 1;
        stoptime = starttime + ttime;
    }
    
    // GUI input is the only thing that can end the search
    open_ended = infinite || (depth == -1 && !timeset && !node_limit);

    // if depth is not available use the "Depth" option
    if (depth == -1)
        depth = fixedDepth;
    
    // search arrays can't hold more plies
    if (depth < 1) depth = 1;
    if (depth > max_ply) depth = max_ply;

    // search position
    search_position(depth, playing);
}

// Finds a file that comes with the engine: in the current folder (GUIs may start the engine from
// another one), next to the engine, or in "subfolder" next to the engine.
// Writes its path to "path" and returns it, or returns "name" if there is no such file.
static const char *find_file(char *path, const char *subfolder, const char *name)
{
    for (int place = 0; place < 3; place++)
    {
        snprintf(path, file_path_size, "%s%s%s%s", place ? engine_folder : "",
                 place == 2 ? subfolder : "", place == 2 ? "/" : "", name);
        
        FILE *file = fopen(path, "rb");
        if (file)
        {
            fclose(file);
            return path;
        }
    }
    return name;
}

static int has_tcennue_extension(const char *path)
{
    size_t len = strlen(path);
    const char *extension = ".tcennue";
    size_t extension_len = strlen(extension);

    return len >= extension_len &&
           strcmp(path + len - extension_len, extension) == 0;
}

static int load_tce_eval_file(const char *path)
{
    if (tce_nnue_load(path) == 0)
    {
        // scores of the previous network are useless now
        clear_hash_table();
        tceNnueLoaded = 1;
        tceNnueFallbackWarned = 0;
        printf("info string loaded TCE NNUE %s\n", path);
        fflush(stdout);
        return 0;
    }

    printf("info string failed to load TCE NNUE %s; keeping previous evaluator\n", path);
    fflush(stdout);
    return 1;
}

// default network is active (it may have been found next to the engine)
static int has_default_eval_file_loaded()
{
    size_t length = strlen(stockfishEvalFile), name_length = strlen(default_eval_file);
    
    return stockfishNnueLoaded && length >= name_length &&
           strcmp(stockfishEvalFile + length - name_length, default_eval_file) == 0;
}

static int load_stockfish_eval_file(const char *path)
{
    if (sf_nnue_load(path) == 0)
    {
        // scores of the previous network are useless now
        clear_hash_table();
        stockfishNnueLoaded = 1;
        snprintf(stockfishEvalFile, sizeof(stockfishEvalFile), "%s", path);
        printf("info string loaded Stockfish NNUE %s\n", path);
        fflush(stdout);
        return 0;
    }

    printf("info string failed to load Stockfish NNUE %s; keeping previous evaluator\n", path);
    fflush(stdout);
    return 1;
}

static void set_eval_backend(const char *backend)
{
    if (strcmp(backend, "stockfish") == 0)
        evalBackend = eval_backend_stockfish;
    else if (strcmp(backend, "tce") == 0)
        evalBackend = eval_backend_tce;
    else
    {
        printf("info string unknown EvalBackend %s\n", backend);
        fflush(stdout);
        return;
    }

    // scores of the previous backend are useless now
    clear_hash_table();
    tceNnueFallbackWarned = 0;

    if (evalBackend == eval_backend_tce && !tceNnueLoaded)
        printf("info string EvalBackend tce selected; set EvalFile to a .tcennue file\n");

    printf("info string EvalBackend set to %s\n", backend);
    fflush(stdout);
}

// file extension tells which backend the network belongs to
static void set_eval_file(const char *path)
{
    if (has_tcennue_extension(path))
        load_tce_eval_file(path);
    
    // the default network is known by its name alone, GUIs often send it back when it's loaded already
    else if (strcmp(path, default_eval_file) == 0)
    {
        char found[file_path_size];
        
        if (!has_default_eval_file_loaded())
            load_stockfish_eval_file(find_file(found, "networks", path));
    }
    
    else
        load_stockfish_eval_file(path);
}

// default book is active (it may have been found next to the engine)
static int default_book_loaded = 0;

// text after "value" of a "setoption" command, it may contain spaces (NULL if it's missing)
static char *option_text(char *command)
{
    char *value = strstr(command, "value ");
    if (value == NULL) return NULL;
    
    value += 6;
    while (*value == ' ') value++;
    
    size_t length = strlen(value);
    while (length && value[length - 1] == ' ') value[--length] = '\0';
    
    return length ? value : NULL;
}

// load an opening book, returns 0 on failure
static int load_book(const char *path)
{
    int count = book_load(path);
    if (count) printf("info string loaded opening book %s with %d moves\n", path, count);
    return count;
}

// main UCI loop
void uci_loop()
{
    // max hash MB
    int max_hash = 1024;
    
    // default MB value
    int mb = 64;

    // reset STDOUT buffer
    setbuf(stdout, NULL);
    
    // user / GUI input line
    char *input;

    // main loop
    while (!quit)
    {
        // make sure output reaches the GUI
        fflush(stdout);
        
        // get user / GUI input
        input = next_input_line(0);
        
        if (input == NULL)
        {
            // no more commands will come
            if (input_closed)
                break;
            
            // wait for more input
            fill_input_buffer();
            continue;
        }
        
        // make sure input is available
        if (input[0] == '\0')
            // continue the loop
            continue;
        
        // parse UCI "isready" command
        if (strncmp(input, "isready", 7) == 0)
        {
            printf("readyok\n");
            continue;
        }
        
        // parse UCI "position" command
        else if (strncmp(input, "position", 8) == 0)
        {
            // call parse position function
            // (hash table is kept, it's still useful for the next move)
            parse_position(input);
        }
        // parse UCI "ucinewgame" command
        else if (strncmp(input, "ucinewgame", 10) == 0)
        {
            // call parse position function
            parse_position("position startpos");
            
            // clear hash table
            clear_hash_table();
            
            // the last game has nothing to do with this one
            memset(history_moves, 0, sizeof(history_moves));
        }
        // parse UCI "go" command
        else if (strncmp(input, "go", 2) == 0)
            // call parse go function
            parse_go(input);
        
        // print material won by a capture (not a part of UCI, for tests)
        else if (strncmp(input, "see ", 4) == 0)
        {
            int move = parse_move(input + 4);
            
            if (move && get_move_capture(move))
                printf("info string see %d\n", exchange_score(move));
            else
                printf("info string see: not a capture\n");
        }
        
        // print the board (not a part of UCI, for people in a terminal)
        else if (strcmp(input, "d") == 0)
            print_board();
        
        // print static evaluation of the current position (not a part of UCI, for tests)
        else if (strncmp(input, "eval", 4) == 0)
        {
            int score = evaluate();
            printf("info string eval %d\n", score); // in the units of the search
        }
        
        // print the key of the position in an opening book (not a part of UCI, for tests)
        else if (strcmp(input, "bookkey") == 0)
        {
            char pieces[64];
            printf("info string book key %016llx\n", get_book_key(pieces));
        }
        
        // parse UCI "quit" command
        else if (strncmp(input, "quit", 4) == 0)
            // quit from the UCI loop (terminate program)
            break;
        
        // parse UCI "uci" command
        else if (strncmp(input, "uci", 3) == 0)
        {
            // print engine info
            printf("id name TOTO %s\n", TOTO_VERSION);
            printf("id author Brxj19\n");
            printf("option name Hash type spin default 64 min 4 max %d\n", max_hash);
            printf("option name Threads type spin default 1 min 1 max %d\n", max_threads);
            printf("option name EvalBackend type combo default tce var stockfish var tce\n");
            printf("option name EvalFile type string default %s\n", default_eval_file);
            printf("option name Depth type spin default 64 min 1 max 64\n");
            printf("option name OwnBook type check default true\n");
            printf("option name BookFile type string default %s\n", default_book_file);
            printf("option name Variety type spin default 0 min 0 max 100\n");
            printf("option name MultiPV type spin default 1 min 1 max %d\n", max_multi_pv);
            printf("uciok\n");
        }
        else if (!strncmp(input, "setoption name Hash value ", 26)) {			
            // init MB
            sscanf(input,"%*s %*s %*s %*s %d", &mb);
            
            // adjust MB if going beyond the aloowed bounds
            if(mb < 4) mb = 4;
            if(mb > max_hash) mb = max_hash;
            
            // set hash table size in MB
            printf("info string hash table size set to %dMB\n", mb);
            init_hash_table(mb);
        }
        else if (strstr(input, "setoption name Threads") != NULL) {
            char *value = option_text(input);
            if (value != NULL) set_threads(atoi(value), mb);
        }
        else if (strstr(input, "setoption name EvalBackend") != NULL) {
            char value[32];
            if (sscanf(input, "setoption name EvalBackend value %31s", value) == 1)
                set_eval_backend(value);
        }
        else if (strstr(input, "setoption name EvalFile") != NULL) {
            char *value = option_text(input);
            if (value != NULL) set_eval_file(value);
        }
        else if (strstr(input, "setoption name OwnBook") != NULL) {
            char *value = option_text(input);
            if (value != NULL) own_book = strcmp(value, "true") == 0;
        }
        else if (strstr(input, "setoption name BookFile") != NULL) {
            char *value = option_text(input);
            
            // GUIs often send the default value back, it's loaded already
            if (value != NULL && !(strcmp(value, default_book_file) == 0 && default_book_loaded))
            {
                char found[file_path_size];
                int is_default = strcmp(value, default_book_file) == 0;
                
                if (load_book(is_default ? find_file(found, "books", value) : value)) default_book_loaded = is_default;
                else printf("info string failed to load opening book %s\n", value);
            }
        }
        else if (strstr(input, "setoption name Variety") != NULL) {
            char *value = option_text(input);
            if (value != NULL)
            {
                variety = atoi(value);
                if (variety < 0) variety = 0;
                if (variety > 100) variety = 100;
            }
        }
        else if (strstr(input, "setoption name MultiPV") != NULL) {
            char *value = option_text(input);
            if (value != NULL)
            {
                multi_pv = atoi(value);
                if (multi_pv < 1) multi_pv = 1;
                if (multi_pv > max_multi_pv) multi_pv = max_multi_pv;
            }
        }
        else if (strstr(input, "setoption name Depth") != NULL)
        {
            int d;
            if (sscanf(input, "setoption name Depth value %d", &d) == 1) {
                if (d < 1) d = 1;
                if (d > 64) d = 64;
                fixedDepth = d;
                // printf("info string Depth set to %d\n", fixedDepth);
                fflush(stdout);
            }
        }

    }
}


/**********************************\
 ==================================
 
              Init all
 
 ==================================
\**********************************/

// remembers the folder of the engine, it stays empty if "engine_path" has none
static void set_engine_folder(const char *engine_path)
{
    const char *slash = strrchr(engine_path, '/');
    
    #ifdef _WIN32
        const char *backslash = strrchr(engine_path, '\\');
        if (slash == NULL || (backslash != NULL && backslash > slash)) slash = backslash;
    #endif
    
    if (slash != NULL)
        snprintf(engine_folder, sizeof(engine_folder), "%.*s", (int)(slash - engine_path + 1), engine_path);
}

// init all variables
void init_all(const char *engine_path)
{
    char path[file_path_size];
    
    set_engine_folder(engine_path);
    
    // init leaper pieces attacks
    init_leapers_attacks();
    
    // init slider pieces attacks
    init_sliders_attacks(bishop);
    init_sliders_attacks(rook);
    
    // init random keys for hashing purposes
    init_random_keys();
    
    // init late move reductions
    init_late_move_reductions();
    
    // init hash table with default 64 MB
    init_hash_table(64);
    
    // init NNUE weights
    const char *network = find_file(path, "networks", default_eval_file);
    if (sf_nnue_load(network) == 0)
    {
        stockfishNnueLoaded = 1;
        snprintf(stockfishEvalFile, sizeof(stockfishEvalFile), "%s", network);
    }
    
    // the opening book is optional
    default_book_loaded = book_load(find_file(path, "books", default_book_file));
    
    if (!stockfishNnueLoaded)
        printf("info string ERROR: %s not found, playing by material only\n", default_eval_file);
    
    // the board is ready even if "go" comes before "position"
    parse_fen(start_position);
}


/**********************************\
 ==================================
 
             Main driver
 
 ==================================
\**********************************/

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--version") == 0)
    {
        printf("TOTO %s (%s)\n", TOTO_VERSION, TOTO_COMMIT);
        return 0;
    }
    
    // init all
    init_all(argc > 0 ? argv[0] : "");
    
    // connect to GUI
    uci_loop();

    // free hash table memory on exit
    free_hash_table();

    return 0;
}
