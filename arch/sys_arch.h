#ifndef _ARCH_SYS_ARCH_H_
#define _ARCH_SYS_ARCH_H_

#include "lwip/opt.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int sys_sem_t;
typedef int sys_mutex_t;
typedef int sys_mbox_t;
typedef int sys_thread_t;
typedef int sys_prot_t;

#define SYS_MBOX_NULL -1
#define SYS_SEM_NULL  -1

sys_prot_t sys_arch_protect(void);
void sys_arch_unprotect(sys_prot_t pval);

#ifdef __cplusplus
}
#endif

#endif /* _ARCH_SYS_ARCH_H_ */
