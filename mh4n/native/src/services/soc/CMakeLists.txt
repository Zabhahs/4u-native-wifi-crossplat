# mh4n_services_soc: soc:U (N1-19), and the host sockets behind it with --internet.
mh4n_module(
    SOURCES
        soc_host.cpp
        soc_u.cpp
    DEPENDS
        mh4n_ipc
        mh4n_kernel
        mh4n_net
)
