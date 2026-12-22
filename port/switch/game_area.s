// Room for the game's code inside the program.  The kit writes the code that it made
// from the player's ROM here; until then there is no game to run.
    .section .text.recca_game_area, "ax", %progbits
    .balign 4096
    .global recca_game_run
    .type recca_game_run, %function
recca_game_run:
    mov w0, #0
    ret
    .ascii "RECCA NX GAME AREA"
    .org recca_game_run + RECCA_GAME_AREA_SIZE
    .size recca_game_run, . - recca_game_run
    .balign 4096
