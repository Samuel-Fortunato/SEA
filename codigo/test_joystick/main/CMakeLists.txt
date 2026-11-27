idf_component_register( SRCS
	"main.c"
	"joystick.c"
	"draw_joysticks.c"
	INCLUDE_DIRS "." PRIV_REQUIRES esp_adc
)
