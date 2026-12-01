#ifndef INPUT_H
#define INPUT_H

// Keyboard and XInput gamepad handling

void ProcessGamepadInput(void);
void RequestDeleteSave(void);
int AnyPlayerInput(void);
int HeroMoveInput(void);

#endif // INPUT_H
