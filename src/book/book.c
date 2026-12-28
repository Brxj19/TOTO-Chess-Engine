#include "book.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint64_t key; uint16_t move, weight; } book_entry;

static book_entry *entries = NULL;
static int entry_count = 0;

// random numbers of the format: 768 for the pieces, 4 for castling, 8 for en passant, 1 for the side to move
static const uint64_t random_numbers[781] = {
#include "polyglot_random.inc"
};

static uint64_t read_number(const unsigned char *bytes, int length)
{
    uint64_t number = 0;
    
    for (int index = 0; index < length; index++)
        number = number << 8 | bytes[index];
    
    return number;
}

static int compare_entries(const void *first, const void *second)
{
    const book_entry *a = first, *b = second;
    
    if (a->key != b->key) return a->key < b->key ? -1 : 1;
    return (int)a->move - (int)b->move;
}

int book_load(const char *path)
{
    // no real book is larger than this
    const long max_bytes = 1L << 30;
    unsigned char bytes[16];
    book_entry *loaded = NULL;
    int count = 0;
    FILE *file = fopen(path, "rb");
    
    if (file == NULL) return 0;
    
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);
    
    if (size >= 16 && size <= max_bytes && size % 16 == 0)
        loaded = malloc((size_t)(size / 16) * sizeof(book_entry));
    
    if (loaded != NULL)
    {
        while (count < size / 16 && fread(bytes, 1, 16, file) == 16)
        {
            loaded[count].key = read_number(bytes, 8);
            loaded[count].move = (uint16_t)read_number(bytes + 8, 2);
            loaded[count].weight = (uint16_t)read_number(bytes + 10, 2);
            count++;
        }
        
        if (count != size / 16)
        {
            free(loaded);
            loaded = NULL;
        }
    }
    
    fclose(file);
    if (loaded == NULL) return 0;
    
    qsort(loaded, (size_t)count, sizeof(book_entry), compare_entries);
    free(entries);
    entries = loaded;
    entry_count = count;
    return count;
}

int book_size(void)
{
    return entry_count;
}

uint64_t book_key(const char pieces[64], int castling, int en_passant_file, int white_to_move)
{
    static const char letters[] = "pPnNbBrRqQkK";
    uint64_t key = 0;
    
    for (int square = 0; square < 64; square++)
        if (pieces[square])
            key ^= random_numbers[64 * (strchr(letters, pieces[square]) - letters) + square];
    
    for (int right = 0; right < 4; right++)
        if (castling & 1 << right)
            key ^= random_numbers[768 + right];
    
    if (en_passant_file >= 0) key ^= random_numbers[772 + en_passant_file];
    if (white_to_move) key ^= random_numbers[780];
    
    return key;
}

int book_choose(uint64_t key, const char pieces[64], uint64_t random_number, char move[6])
{
    // first entry of the position
    int first = 0, end = entry_count;
    
    while (first < end)
    {
        int middle = first + (end - first) / 2;
        if (entries[middle].key < key) first = middle + 1;
        else end = middle;
    }
    
    uint64_t total = 0;
    for (int index = first; index < entry_count && entries[index].key == key; index++)
        total += entries[index].weight;
    
    // moves with weight 0 are never played
    if (total == 0) return 0;
    
    random_number %= total;
    
    int chosen = first;
    while (random_number >= entries[chosen].weight)
        random_number -= entries[chosen++].weight;
    
    int code = entries[chosen].move;
    int target = code & 63, source = code >> 6 & 63, promotion = code >> 12 & 7;
    
    // the format writes castling as the king taking the rook
    if ((pieces[source] == 'K' && source == 4 && (target == 0 || target == 7) && pieces[target] == 'R') ||
        (pieces[source] == 'k' && source == 60 && (target == 56 || target == 63) && pieces[target] == 'r'))
        target = target > source ? source + 2 : source - 2;
    
    move[0] = (char)('a' + source % 8);
    move[1] = (char)('1' + source / 8);
    move[2] = (char)('a' + target % 8);
    move[3] = (char)('1' + target / 8);
    move[4] = (promotion >= 1 && promotion <= 4) ? " nbrq"[promotion] : '\0';
    move[5] = '\0';
    return 1;
}
