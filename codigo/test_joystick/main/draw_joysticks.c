#include "draw_joysticks.h"
#include <stdio.h>

#define WIDTH 21
#define HEIGHT 7

static void draw_row(int row, int x, int y)
{
    for (int col = 0; col < WIDTH; col++) {
        char c = ' ';
        if (col == x && row == y)
            c = 'O';
        else if (col == WIDTH / 2 && row == HEIGHT / 2)
            c = '+';
        else if (row == HEIGHT / 2)
            c = '-';
        else if (col == WIDTH / 2)
            c = '|';
        else if (row == 0 || row == HEIGHT - 1)
            c = (col == 0 || col == WIDTH - 1) ? '+' : '-';
        else if (col == 0 || col == WIDTH - 1)
            c = '|';
        putchar(c);
    }
}

// Desenha até dois joysticks por linha (último eixo isolado fica no centro em Y).
static void draw_pair(const int *values, unsigned axis_count, const char *label)
{
    for (unsigned first = 0; first < axis_count; first += 4) {
        unsigned n = axis_count - first >= 3 ? 2 : 1;
        int x[2], y[2];
        for (unsigned j = 0; j < n; j++) {
            unsigned axis = first + j * 2;
            x[j] = (values[axis] * (WIDTH - 1) + JOYSTICK_MAX / 2) / JOYSTICK_MAX;
            y[j] = axis + 1 < axis_count
                ? ((JOYSTICK_MAX - values[axis + 1]) * (HEIGHT - 1) + JOYSTICK_MAX / 2) / JOYSTICK_MAX
                : HEIGHT / 2;
            printf("J%u %-18s%s", axis / 2 + 1, label, j + 1 < n ? "   " : "\n");
        }
        for (int row = 0; row < HEIGHT; row++) {
            for (unsigned j = 0; j < n; j++) {
                draw_row(row, x[j], y[j]);
                printf("%s", j + 1 < n ? "   " : "\n");
            }
        }
        for (unsigned j = 0; j < n; j++) {
            unsigned axis = first + j * 2;
            printf("X:%4d ", values[axis]);
            if (axis + 1 < axis_count)
                printf("Y:%4d", values[axis + 1]);
            else
                printf("Y:   -");
            printf("%s", j + 1 < n ? "           " : "\n");
        }
    }
}

void draw_joysticks(const int *a, const int *filtered,
                    const joystick_calibration_t *cal,
                    unsigned axis_count, unsigned selected)
{
    printf("\033[H");
    draw_pair(filtered, axis_count, "RAW (filtered)");
    putchar('\n');
    draw_pair(a, axis_count, "Calibrated");

    printf("\n  Axis     Min  Center   Max\n");
    for (unsigned i = 0; i < axis_count; i++) {
        printf("%c J%u %c    %4d   %4d  %4d\n",
               i == selected ? '>' : ' ', i / 2 + 1, i % 2 ? 'Y' : 'X',
               cal[i].min, cal[i].center, cal[i].max);
    }
    printf("[1/3] Min    [4/6] Center    [7/9] Max\n");
    printf("[2/8] Select axis           [5] Reset\033[K");
    fflush(stdout);
}
