PWD := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))

obj-$(CONFIG_BERLIN_VPP_MEM) += vpp_mem.o

ifeq ($(CONFIG_ION), y)
obj-$(CONFIG_BERLIN_VPP_MEM) += vpp_mem_ion.o
HEADER_PATH  += -I$(srctree)/drivers/staging/android/
else
ifeq ($(CONFIG_DMABUF_HEAPS), y)
obj-$(CONFIG_BERLIN_VPP_MEM) += vpp_mem_dmabuf.o
else
obj-$(CONFIG_BERLIN_VPP_MEM) += vpp_mem_kmem.o
endif
endif

HEADER_PATH  += -I$(PWD)include/

ccflags-y += $(HEADER_PATH)
ccflags-y += -Werror

