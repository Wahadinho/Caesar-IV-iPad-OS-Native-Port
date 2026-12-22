#pragma once
#include <stdint.h>
#include <mach/vm_map.h>
typedef uint64_t mach_vm_address_t;
typedef uint64_t mach_vm_size_t;
typedef uint64_t mach_vm_offset_t;
static inline kern_return_t mach_vm_map(vm_map_t t, mach_vm_address_t *a, mach_vm_size_t s, mach_vm_offset_t m, int f, mem_entry_name_port_t o, memory_object_offset_t off, boolean_t c, vm_prot_t cur, vm_prot_t max, vm_inherit_t inh) {
    return vm_map(t, (vm_address_t *)a, (vm_size_t)s, (vm_offset_t)m, f, o, off, c, cur, max, inh);
}
static inline kern_return_t mach_vm_allocate(vm_map_t t, mach_vm_address_t *a, mach_vm_size_t s, int f) {
    return vm_allocate(t, (vm_address_t *)a, (vm_size_t)s, f);
}
static inline kern_return_t mach_vm_deallocate(vm_map_t t, mach_vm_address_t a, mach_vm_size_t s) {
    return vm_deallocate(t, (vm_address_t)a, (vm_size_t)s);
}
static inline kern_return_t mach_vm_protect(vm_map_t t, mach_vm_address_t a, mach_vm_size_t s, boolean_t m, vm_prot_t p) {
    return vm_protect(t, (vm_address_t)a, (vm_size_t)s, m, p);
}
static inline kern_return_t mach_vm_region(vm_map_t t, mach_vm_address_t *a, mach_vm_size_t *s, vm_region_flavor_t fl, vm_region_info_t info, mach_msg_type_number_t *cnt, mach_port_t *obj) {
    return vm_region_64(t, (vm_address_t *)a, (vm_size_t *)s, fl, info, cnt, obj);
}
extern kern_return_t mach_vm_page_range_query(vm_map_t target_map, mach_vm_address_t address, mach_vm_size_t size, mach_vm_address_t dispositions, mach_vm_size_t *dispositions_count);
