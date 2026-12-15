#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "esp_log.h"
#include "tx_runtime.h"
#include "esp_timer.h"

// Adaptado do visualizador de test_joystick: três planos XY por heartbeat.
#define PLOT_WIDTH 21
#define PLOT_HEIGHT 7

// A task de diagnóstico é a única que escreve no dashboard.
// Os logs ESP-IDF são guardados num pequeno histórico, sem I/O no callback.
#define DIAG_LOG_COUNT 12
#define DIAG_LOG_WIDTH (3 * PLOT_WIDTH + 4)
#define DIAG_LOG_LENGTH 256

static portMUX_TYPE log_lock = portMUX_INITIALIZER_UNLOCKED;
typedef struct {
	char text[DIAG_LOG_LENGTH + 1];
	uint32_t count;
} diag_log_t;

static diag_log_t log_history[DIAG_LOG_COUNT];
static unsigned log_next, log_used;

// ESP-IDF inclui o timestamp em cada mensagem. Ignorá-lo na comparação,
// mas preservar o nível, a tag e o conteúdo para distinguir erros diferentes.
static const char *log_key(const char *line)
{
	if ((line[0] == 'E' || line[0] == 'W' || line[0] == 'I' ||
	     line[0] == 'D' || line[0] == 'V') && line[1] == ' ' && line[2] == '(') {
		const char *end = strchr(line + 3, ')');
		if (end && end[1] == ' ')
			return end + 2;
	}
	return line;
}

static void record_log(const char *line)
{
	for (unsigned i = 0; i < log_used; i++) {
		diag_log_t *entry = &log_history[i];
		if (entry->text[0] == line[0] &&
		    strcmp(log_key(entry->text), log_key(line)) == 0) {
			if (entry->count < UINT32_MAX)
				entry->count++;
			return;
		}
	}
	diag_log_t *entry = &log_history[log_next];
	memcpy(entry->text, line, sizeof(entry->text));
	entry->count = 1;
	log_next = (log_next + 1) % DIAG_LOG_COUNT;
	if (log_used < DIAG_LOG_COUNT)
		log_used++;
}

static int capture_log(const char *format, va_list args)
{
	char line[DIAG_LOG_LENGTH + 1] = {0};
	int n = vsnprintf(line, sizeof(line), format, args);
	if (n <= 0)
		return n;

	// Uma mensagem por entrada; não enviar sequências de controlo ao terminal.
	for (char *p = line; *p; p++) {
		if (*p == '\n' || *p == '\r') {
			*p = '\0';
			break;
		}
		if ((unsigned char)*p < 32)
			*p = ' ';
	}
	if (line[0]) {
		taskENTER_CRITICAL(&log_lock);
		record_log(line);
		taskEXIT_CRITICAL(&log_lock);
	}
	return n;
}

static void section(const char *title)
{
	printf("-- %-16s ", title);
	for (int i = 20; i < DIAG_LOG_WIDTH; i++)
		putchar('-');
	printf("\033[K\n");
}

static void draw_logs(void)
{
	static diag_log_t lines[DIAG_LOG_COUNT];
	unsigned used, next;
	taskENTER_CRITICAL(&log_lock);
	memcpy(lines, log_history, sizeof(lines));
	used = log_used;
	next = log_next;
	taskEXIT_CRITICAL(&log_lock);

	section("RECENT LOGS");

	// Uma mensagem por linha lógica: o terminal trata da quebra de linha.
	for (unsigned i = 0; i < used; i++) {
		const diag_log_t *entry = &lines[(next + DIAG_LOG_COUNT - used + i) % DIAG_LOG_COUNT];
		printf("%s", entry->text);
		if (entry->count > 1)
			printf(" [x%lu]", (unsigned long)entry->count);
		printf("\033[K\n");
	}
	if (!used)
		printf("(No messages)\033[K\n");
}

static void draw_controls(const joystick_sample_t *adc, bool adc_ready,
                          const imu_sample_t *imu, bool imu_ready, int64_t now)
{
	bool adc_fresh = adc_ready && now - adc->timestamp_us <= TX_INPUT_MAX_AGE_MS * 1000;
	bool imu_fresh = imu_ready && now - imu->timestamp_us <= TX_INPUT_MAX_AGE_MS * 1000;
	int x[3] = {0}, y[3] = {0};
	bool fresh[] = {adc_fresh, adc_fresh, imu_fresh};
	if (adc_fresh) {
		x[0] = adc->normalized[0]; y[0] = adc->normalized[1];
		x[1] = adc->normalized[2]; y[1] = adc->normalized[3];
	}
	if (imu_fresh) {
		x[2] = imu->roll; y[2] = imu->pitch;
	}

	printf("%-21s  %-21s  %s\033[K\n", "Joystick 1 (X/Y)", "Joystick 2 (X/Y)", "IMU (Roll/Pitch)");
	for (unsigned i = 0; i < 3; i++) {
		x[i] = ((x[i] - CONTROL_MIN) * (PLOT_WIDTH - 1) + CONTROL_MAX) /
		       (CONTROL_MAX - CONTROL_MIN);
		y[i] = ((CONTROL_MAX - y[i]) * (PLOT_HEIGHT - 1) + CONTROL_MAX) /
		       (CONTROL_MAX - CONTROL_MIN);
	}
	for (int row = 0; row < PLOT_HEIGHT; row++) {
		char line[3 * PLOT_WIDTH + 4 + 1];
		unsigned pos = 0;
		for (unsigned i = 0; i < 3; i++) {
			for (int col = 0; col < PLOT_WIDTH; col++) {
				char c = ' ';
				if (fresh[i] && col == x[i] && row == y[i])
					c = 'X';
				else if (col == PLOT_WIDTH / 2 && row == PLOT_HEIGHT / 2)
					c = fresh[i] ? '+' : '?';
				else if (row == PLOT_HEIGHT / 2)
					c = '-';
				else if (col == PLOT_WIDTH / 2)
					c = '|';
				else if (row == 0 || row == PLOT_HEIGHT - 1)
					c = (col == 0 || col == PLOT_WIDTH - 1) ? '+' : '-';
				else if (col == 0 || col == PLOT_WIDTH - 1)
					c = '|';
				line[pos++] = c;
			}
			if (i < 2) {
				line[pos++] = ' ';
				line[pos++] = ' ';
			}
		}
		line[pos] = '\0';
		printf("%s\033[K\n", line);
	}
}

// Formato comum para as idades das amostras e do último envio.
static void format_age(char out[32], bool available, int64_t age_us)
{
	if (available)
		snprintf(out, 32, "%lld ms", (long long)(age_us / 1000));
	else
		snprintf(out, 32, "--");
}


void tx_diagnostics_init(void)
{
	esp_log_set_vprintf(capture_log);
}

void task_diagnostics(void *arg)
{
	tx_context_t *ctx = arg;
	TickType_t last_wake = xTaskGetTickCount();

	// Limpar uma única vez; os heartbeats seguintes atualizam o mesmo espaço.
	printf("\033[?25l\033[2J");
	while (1) {
		joystick_sample_t adc;
		imu_sample_t imu;

		// Ler as amostras sem as retirar das queues.
		bool adc_ready = xQueuePeek(ctx->adc_queue, &adc, 0) == pdTRUE;
		bool imu_ready = xQueuePeek(ctx->imu_queue, &imu, 0) == pdTRUE;

		// Copiar os contadores numa secção crítica curta.
		tx_diagnostics_t diag;
		taskENTER_CRITICAL(&ctx->diagnostics_lock);
		diag = ctx->diagnostics;
		taskEXIT_CRITICAL(&ctx->diagnostics_lock);

		int64_t now = esp_timer_get_time();
		printf("\033[H");
		section("TX / INPUTS");
		draw_controls(&adc, adc_ready, &imu, imu_ready, now);

		bool adc_fresh = adc_ready && now - adc.timestamp_us <= TX_INPUT_MAX_AGE_MS * 1000;
		bool imu_fresh = imu_ready && now - imu.timestamp_us <= TX_INPUT_MAX_AGE_MS * 1000;
		bool linked = diag.control_sent && now - diag.last_control_us <= FAILSAFE_TIMEOUT_MS * 1000;
		char age[32], rssi[16];

		section("HARDWARE");
		format_age(age, adc_ready, adc_ready ? now - adc.timestamp_us : 0);
		printf("%-8s %-10s | %-9s %10s | %-10s %10lu\033[K\n",
		       "ADC", !diag.adc_initialized ? "OFFLINE" : adc_fresh ? "OK" : adc_ready ? "STALE" : "NO SAMPLE",
		       "Age", age, "Errors", (unsigned long)diag.adc_errors);
		format_age(age, imu_ready, imu_ready ? now - imu.timestamp_us : 0);
		printf("%-8s %-10s | %-9s %10s | %-10s %10lu\033[K\n",
		       "IMU", !diag.imu_initialized ? "OFFLINE" : imu_fresh ? "OK" : imu_ready ? "STALE" : "NO SAMPLE",
		       "Age", age, "Errors", (unsigned long)diag.imu_errors);
		printf("%-8s %-10s | %-9s %10u | %-10s %10lu\033[K\n",
		       "Buttons", diag.buttons_online ? "OK" : "OFFLINE", "Pending", (unsigned)uxQueueMessagesWaiting(ctx->button_queue),
		       "Drops", (unsigned long)diag.button_drops);
		printf("%-8s %-10s | %-9s %10lu | %-10s %10lu\033[K\n",
		       "LCD", diag.lcd_online ? "OK" : "OFFLINE",
		       "Drops", (unsigned long)diag.lcd_disconnects,
		       "Recovered", (unsigned long)diag.lcd_recoveries);

		printf("%-8s %-10s\033[K\n", "Settings", diag.settings_loaded ? "OK" : "NOT OK");
		section("ESP-NOW");
		format_age(age, diag.control_sent != 0, diag.control_sent ? now - diag.last_control_us : 0);
		if (diag.last_rssi)
			snprintf(rssi, sizeof(rssi), "%d dBm", (int)diag.last_rssi);
		else
			snprintf(rssi, sizeof(rssi), "--");
		printf("%-8s %-10s | %-9s %10s | %-10s %10s\033[K\n",
		       "Link", !diag.radio_online ? "OFFLINE" : linked ? "OK" : "NO ACK", "Last sent", age, "RX RSSI", rssi);
		printf("%-19s | %-9s %10lu | %-10s %10lu\033[K\n",
		       "CONTROL", "Sent", (unsigned long)diag.control_sent,
		       "Errors", (unsigned long)diag.send_errors);
		printf("%-19s | %-9s %10lu | %-10s %10lu\033[K\n",
		       "Timeouts", "Callback", (unsigned long)diag.callback_timeouts,
		       "CONFIG", (unsigned long)diag.config_timeouts);
		printf("%-19s | %-9s %10lu | %-21s\033[K\n",
		       "Replies", "Drops", (unsigned long)diag.reply_drops, "");
		draw_logs();
		printf("\033[J");
		fflush(stdout);

		if (xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(DIAGNOSTICS_PERIOD_MS)) == pdFALSE) {
			vTaskDelay(1);
			last_wake = xTaskGetTickCount();
		}
	}
}
