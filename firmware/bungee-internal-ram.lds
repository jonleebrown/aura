SECTIONS
{
    .bungee_input (NOLOAD) :
    {
        . = ALIGN(32);
        *(.bungee_input)
        . = ALIGN(32);
    } > RAM_D2
}
INSERT AFTER .sdram_bss;
