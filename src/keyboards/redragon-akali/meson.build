kb_dir = meson.current_source_dir()

keyboards += {
    'redragon-akali' : {
        'dir' : kb_dir,
        'platform' : 'sh68f90',
        'icp_part' : 'sh68f90a',  # the part name sinodude programs it as, over ICP
        'flash_platform' : 'sh68f90',  # sinowisp has no redragon-akali preset yet
        'src' : files(
            'user_matrix.c',
            'user_init.c',
            'user_sleep.c',
            'kb.c',
        ),
        'boot_src' : files('user_matrix.c', 'user_init.c'),
        'layouts' : {
            'default' : {
                'dir' : kb_dir / 'layouts/default',
                'src' : files(
                    'layouts/default/badapple_data.c',
                    'layouts/default/indicators.c',
                    'layouts/default/layout.c',
                ),
            },
        },
        'options' : {
            'vendor_id' : '0x258a',
            'product_id' : '0x0049',
            'manufacturer' : 'Redragon',
            'product' : 'Akali K642WGO-RGB',
        },
    },
}
