#include "kbdef.h"
#include "user_init.h"
#include "gpio.h"
#include "pwm.h"

// The stock firmware runs all four PWM groups from the same 0x0438 period with
// the PWM clock at SYSCLK/4. The same value keeps the LED current in the range
// the board was designed for.
#define PWM_PERD 0x0438

#define PWM_PERDH_INIT ((uint8_t)(PWM_PERD >> 8))
#define PWM_PERDL_INIT ((uint8_t)(PWM_PERD))

void user_pwm_init(void);

void user_init(void)
{
    user_gpio_init();
    user_pwm_init();
}

void user_gpio_init(void)
{
    // Columns idle high, push-pull outputs.
    GPIO_DIR_WRITE(0, KB_C_P0_MASK);
    GPIO_DIR_WRITE(4, KB_C_P4_MASK);
    GPIO_DIR_WRITE(5, KB_C_P5_MASK);
    GPIO_DIR_WRITE(6, KB_C_P6_MASK);
    GPIO_DIR_WRITE(7, KB_C_P7_MASK | 0xE0); // P7.5-P7.7 are PWM30-PWM32

    GPIO_WRITE(0, KB_C_P0_MASK);
    GPIO_WRITE(4, KB_C_P4_MASK);
    GPIO_WRITE(5, KB_C_P5_MASK | KB_R_P5_MASK);
    GPIO_WRITE(6, KB_C_P6_MASK);
    GPIO_WRITE(7, KB_C_P7_MASK | KB_R_P7_MASK);

    // RGB PWM pins: P1.0-P1.5, P2.0-P2.5, P3.0-P3.5. Idle low so the LEDs stay
    // dark while the PWM groups are parked for matrix scanning.
    GPIO_DIR_WRITE(1, 0x3F);
    GPIO_DIR_WRITE(2, 0x3F);
    GPIO_DIR_WRITE(3, 0x3F);
    GPIO_WRITE(1, 0x00);
    GPIO_WRITE(2, 0x00);
    GPIO_WRITE(3, 0x00);

    // The stock init sets these ports to the 25 mA drive setting as well.
    DRVCON = DRVCON_UNLOCK_P1;
    P1DRV  = GPIO_DRIVE_25MA;
    DRVCON = DRVCON_UNLOCK_P2;
    P2DRV  = GPIO_DRIVE_25MA;
    DRVCON = DRVCON_UNLOCK_P3;
    P3DRV  = GPIO_DRIVE_25MA;
    DRVCON = DRVCON_UNLOCK_P5;
    P5DRV  = GPIO_DRIVE_25MA;
    DRVCON = DRVCON_LOCK;

    // P5 and P7 mix rows and columns, so only the row bits get pull-ups.
    GPIO_PULLUP_WRITE(0, 0);
    GPIO_PULLUP_WRITE(4, 0);
    GPIO_PULLUP_WRITE(5, KB_R_P5_MASK);
    GPIO_PULLUP_WRITE(6, 0);
    GPIO_PULLUP_WRITE(7, KB_R_P7_MASK);
}

void user_pwm_init(void)
{
    // Period registers must be written high byte first.
    PWM0PERDH = PWM_PERDH_INIT;
    PWM0PERDL = PWM_PERDL_INIT;
    PWM1PERDH = PWM_PERDH_INIT;
    PWM1PERDL = PWM_PERDL_INIT;
    PWM2PERDH = PWM_PERDH_INIT;
    PWM2PERDL = PWM_PERDL_INIT;
    PWM3PERDH = PWM_PERDH_INIT;
    PWM3PERDL = PWM_PERDL_INIT;

    // Stock phase biases: framebuffer word i drives DUTY2 with 0x26+i added.
    // DUTY1 carries the same bias, so a zero colour leaves DUTY1 == DUTY2
    // (inactive) instead of an inverted pulse.
    SET_PWM_DUTY(PWM20, 0x26, 0x26);
    SET_PWM_DUTY(PWM21, 0x27, 0x27);
    SET_PWM_DUTY(PWM22, 0x28, 0x28);
    SET_PWM_DUTY(PWM23, 0x29, 0x29);
    SET_PWM_DUTY(PWM24, 0x2A, 0x2A);
    SET_PWM_DUTY(PWM25, 0x2B, 0x2B);

    SET_PWM_DUTY(PWM10, 0x2C, 0x2C);
    SET_PWM_DUTY(PWM11, 0x2D, 0x2D);
    SET_PWM_DUTY(PWM12, 0x2E, 0x2E);
    SET_PWM_DUTY(PWM13, 0x2F, 0x2F);
    SET_PWM_DUTY(PWM14, 0x30, 0x30);
    SET_PWM_DUTY(PWM15, 0x31, 0x31);

    SET_PWM_DUTY(PWM03, 0x32, 0x32);
    SET_PWM_DUTY(PWM04, 0x33, 0x33);
    SET_PWM_DUTY(PWM05, 0x34, 0x34);
    SET_PWM_DUTY(PWM00, 0x35, 0x35);
    SET_PWM_DUTY(PWM01, 0x36, 0x36);
    SET_PWM_DUTY(PWM02, 0x37, 0x37);

    SET_PWM_DUTY(PWM30, 0x38, 0x38);
    SET_PWM_DUTY(PWM31, 0x39, 0x39);
    SET_PWM_DUTY(PWM32, 0x3A, 0x3A);
    SET_PWM_DUTY(PWM33, 0, 0);

    // Park every group: outputs off while the matrix scanner owns the shared
    // column pins.
    PWM00CON = PWM_CON_PARKED;
    PWM01CON = 0;
    PWM02CON = 0;
    PWM03CON = 0;
    PWM04CON = 0;
    PWM05CON = 0;

    PWM10CON = PWM_CON_PARKED;
    PWM11CON = 0;
    PWM12CON = 0;
    PWM13CON = 0;
    PWM14CON = 0;
    PWM15CON = 0;

    PWM20CON = PWM_CON_PARKED;
    PWM21CON = 0;
    PWM22CON = 0;
    PWM23CON = 0;
    PWM24CON = 0;
    PWM25CON = 0;

    PWM30CON = PWM_CON_PARKED;
    PWM31CON = 0;
    PWM32CON = 0;
    PWM33CON = 0;
}
