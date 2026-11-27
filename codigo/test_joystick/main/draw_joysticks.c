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

static void draw_pair(const int values[JOYSTICK_AXES], const char *label)
{
    int x[2], y[2];
    for (int j = 0; j < 2; j++) {
        x[j] = (values[j * 2] * (WIDTH - 1) + JOYSTICK_MAX / 2)
               / JOYSTICK_MAX;
        y[j] = ((JOYSTICK_MAX - values[j * 2 + 1]) * (HEIGHT - 1)
                + JOYSTICK_MAX / 2) / JOYSTICK_MAX;
    }

    printf("J1 %-18s   J2 %s\n", label, label);
    for (int row = 0; row < HEIGHT; row++) {
        draw_row(row, x[0], y[0]);
        printf("   ");
        draw_row(row, x[1], y[1]);
        putchar('\n');
    }
    printf("X:%4d Y:%4d           X:%4d Y:%4d\n",
           values[0], values[1], values[2], values[3]);
}

void draw_joysticks(const int a[JOYSTICK_AXES],
                    const int filtered[JOYSTICK_AXES],
                    const joystick_calibration_t cal[JOYSTICK_AXES],
                    unsigned selected)
{
    printf("\033[H");
    draw_pair(filtered, "RAW (filtered)");
    putchar('\n');
    draw_pair(a, "Calibrated");

    printf("\n  Axis     Min  Center   Max\n");
    const char *names[] = {"J1 X", "J1 Y", "J2 X", "J2 Y"};
    for (int i = 0; i < JOYSTICK_AXES; i++) {
        printf("%c %-5s   %4d   %4d  %4d\n",
               i == (int)selected ? '>' : ' ', names[i],
               cal[i].min, cal[i].center, cal[i].max);
    }
    printf("[1/3] Min    [4/6] Center    [7/9] Max\n");
    printf("[2/8] Select axis           [5] Reset\033[K");
    fflush(stdout);
}
