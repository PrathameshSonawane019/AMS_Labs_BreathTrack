import os

Import("env")


CONFIRMATION_VARIABLE = "BT_HARDWARE_VERIFIED"
CONFIRMATION_VALUE = "GPIO25_GPIO26_CONFIRMED"


def require_hardware_confirmation(source, target, environment):
    del source, target, environment
    if os.environ.get(CONFIRMATION_VARIABLE) == CONFIRMATION_VALUE:
        return
    print(
        "ERROR: Upload blocked. Confirm continuity from carrier CAN_TX/CAN_RX "
        "to ESP32 GPIO25/GPIO26, then set "
        f"{CONFIRMATION_VARIABLE}={CONFIRMATION_VALUE} for this upload only."
    )
    env.Exit(1)


env.AddPreAction("upload", require_hardware_confirmation)
