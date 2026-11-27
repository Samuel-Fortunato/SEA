#include <stdio.h>

#define WIDTH  21
#define HEIGHT 11
#define ADC_MAX 4095

void draw_joysticks(const int a[4])
{
	int x[2], y[2];

	for (int j = 0; j < 2; j++) {
		x[j] = a[j * 2] * (WIDTH - 1) / ADC_MAX;
		y[j] = (ADC_MAX - a[j * 2 + 1]) * (HEIGHT - 1) / ADC_MAX;
	}

	printf("\033[H");

	printf("      Joystick 1            Joystick 2\n\n");

	for (int row = 0; row < HEIGHT; row++) {
		for (int j = 0; j < 2; j++) {
			for (int col = 0; col < WIDTH; col++) {
				char c = ' ';

				if (col == x[j] && row == y[j])
					c = 'O';
				else if (col == WIDTH / 2 && row == HEIGHT / 2)
					c = '+';
				else if (row == HEIGHT / 2)
					c = '-';
				else if (col == WIDTH / 2)
					c = '|';
				else if (row == 0 || row == HEIGHT - 1)
					c = '-';
				else if (col == 0 || col == WIDTH - 1)
					c = '|';

				putchar(c);
			}

			printf("    ");
		}
		putchar('\n');
	}

	printf("\nX: %4d  Y: %4d        X: %4d  Y: %4d\n",
			 a[0], a[1], a[2], a[3]);

	fflush(stdout);
}
