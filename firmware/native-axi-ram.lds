SECTIONS
{
    .axi_bss (NOLOAD) :
    {
        . = ALIGN(32);
        *(.axi_bss)
        . = ALIGN(32);
    } > SRAM
}
INSERT AFTER .sdram_bss;
