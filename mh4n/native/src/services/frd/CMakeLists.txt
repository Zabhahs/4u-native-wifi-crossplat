# mh4n_services_frd: frd:u (N1-19), and the login to the account server behind it with --internet.
mh4n_module(
    SOURCES
        frd_u.cpp
        nasc.cpp
    DEPENDS
        mh4n_ipc
        mh4n_kernel
        mh4n_runtime
        mh4n_services_cfg
        mh4n_services_nwm
    THIRD_PARTY
        mh4n_fmt
)
