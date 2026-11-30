#include "draw_mpu6050.h"
#include <math.h>
#include <stdio.h>

#define WIDTH 21            /**< Largura dos gráficos em caracteres */
#define HEIGHT 7            /**< Altura do gráfico de inclinação */
#define ACCEL_RANGE 2.0f     /**< Range do acelerómetro (+/-2 g) */
#define GYRO_RANGE 250.0f    /**< Range do giroscópio (+/-250 deg/s) */
#define RAD_TO_DEG 57.2957795f /**< Fator de conversão radianos -> graus (180/pi) */

/**
 * @brief Limita um valor ao intervalo [-limit, limit]
 *
 * @param value Valor a limitar
 * @param limit Limite positivo
 * @return Valor limitado ao intervalo
 */
static float clamp(float value, float limit)
{
    return fmaxf(-limit, fminf(limit, value));
}

/**
 * @brief Desenha uma barra centrada em zero, preenchida no sentido do valor medido
 *
 * @param value Valor a representar
 * @param range Valor máximo em módulo da escala
 */
static void draw_bar(float value, float range)
{
    int center = WIDTH / 2;
    // Normaliza o valor entre -1 e 1 e converte para uma posição na barra
    int end = center + (int)lroundf(clamp(value, range) / range * center);

    putchar('[');
    for (int i = 0; i < WIDTH; i++) {
        // Marca o zero com | e preenche entre o centro e a posição calculada
        char c = ' ';
        if (i == center)
            c = '|';
        else if ((i >= end && i < center) || (i > center && i <= end))
            c = '=';
        putchar(c);
    }
    putchar(']');
}

/**
 * @brief Desenha um gráfico 2D da inclinação (roll horizontal, pitch vertical)
 *
 * @param roll Ângulo de roll em graus (-180 a 180)
 * @param pitch Ângulo de pitch em graus (-90 a 90)
 */
static void draw_tilt(float roll, float pitch)
{
    // Converte os ângulos em coordenadas do gráfico
    // Y é invertido porque as linhas do terminal crescem de cima para baixo
    int x = (int)lroundf((clamp(roll, 180.0f) + 180.0f) / 360.0f * (WIDTH - 1));
    int y = (int)lroundf((90.0f - clamp(pitch, 90.0f)) / 180.0f * (HEIGHT - 1));

    printf("Inclination (accelerometer only)\033[K\n");
    printf("Roll: %+7.1f deg   Pitch: %+6.1f deg\033[K\n", roll, pitch);
    for (int row = 0; row < HEIGHT; row++) {
        for (int col = 0; col < WIDTH; col++) {
            // O ponto tem prioridade sobre os eixos e os limites do gráfico
            char c = ' ';
            if (row == y && col == x)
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
        printf("\033[K\n");
    }
    printf("-180       0     +180  Roll (deg)\033[K\n");
}

void draw_mpu6050(const mpu6050_sample_t *sample)
{
    // Valores nos eixos físicos do MPU, usados nas barras
    const float accel[] = {sample->ax, sample->ay, sample->az};
    const float gyro[] = {sample->gx, sample->gy, sample->gz};
    const char axes[] = "XYZ";

    // Referencial da breadboard: X para a frente, Y para a esquerda, Z para cima.
    // O MPU esta montado verticalmente: X para tras, Y para cima, Z para a esquerda.
    float ax = -sample->ax;
    float ay = sample->az;
    float az = sample->ay;

    // Estima roll e pitch a partir da direção da aceleração da gravidade.
    // Assume que o sensor está parado ou com pouca aceleração linear.
    float roll = atan2f(ay, az) * RAD_TO_DEG;
    float pitch = atan2f(-ax, hypotf(ay, az)) * RAD_TO_DEG;

    // Escreve por cima do frame anterior e limpa os restos no fim de cada linha.
    printf("\033[?25l\033[H"); // Esconde o cursor e volta ao topo
    printf("MPU6050 | Temperature: %5.1f C\033[K\n\033[K\n", sample->temp);
    printf("Accelerometer [g]                Gyroscope [deg/s]\033[K\n");
    printf("     -2       0       +2              -250      0      +250\033[K\n");
    // Desenha uma barra para cada eixo de aceleração e velocidade angular
    for (int i = 0; i < 3; i++) {
        printf("%c ", axes[i]);
        draw_bar(accel[i], ACCEL_RANGE);
        printf(" %+6.3f   %c ", accel[i], axes[i]);
        draw_bar(gyro[i], GYRO_RANGE);
        printf(" %+7.2f\033[K\n", gyro[i]);
    }
    printf("\033[K\n");
    draw_tilt(roll, pitch);
    printf("\033[K\nTilt valid mainly at rest. Yaw not measured.\033[J");
    // Envia o que resta no buffer de stdout para o terminal
    fflush(stdout);
}
