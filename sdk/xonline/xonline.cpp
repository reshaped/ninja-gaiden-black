// the library's object, and the xonline.h calls that only call its members

#include <windef.h>
#include <winnt.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/section.h"

CXo *xo_object;

HRESULT __stdcall XOnlineTaskContinue(XONLINETASK_HANDLE task)
{
    return xo_object->task_continue(task);
}

HRESULT __stdcall XOnlineTaskClose(XONLINETASK_HANDLE task)
{
    return xo_object->task_close(task);
}

HRESULT __stdcall XOnlineGetUsers(XONLINE_USER *users, DWORD *count)
{
    return xo_object->users_get(users, count);
}

HRESULT __stdcall XOnlineLogon(XONLINE_USER *users, DWORD *services,
                               DWORD service_count, void *event,
                               XONLINETASK_HANDLE *task)
{
    return xo_object->logon_start(users, services, service_count, event, task);
}

HRESULT __stdcall XOnlineLogonTaskGetResults(XONLINETASK_HANDLE task)
{
    return xo_object->logon_results(task);
}

XONLINE_USER *__stdcall XOnlineGetLogonUsers(void)
{
    return xo_object->logon_users();
}

HRESULT __stdcall XOnlineGetServiceInfo(DWORD service,
                                        XONLINE_SERVICE_INFO *info)
{
    return xo_object->service_info_get(service, info);
}

HRESULT __stdcall XOnlineTitleUpdate(DWORD context)
{
    return xo_object->title_update(context);
}

HRESULT __stdcall XOnlineTitleUpdateWithData(XoLaunchData *request)
{
    return xo_object->title_update_with_data(request);
}

HRESULT __stdcall XOnlineStatsSet(DWORD count, const XONLINE_STAT_SPEC *specs,
                                  void *event, XONLINETASK_HANDLE *task)
{
    return xo_object->stats_set(count, specs, event, task);
}

HRESULT __stdcall XOnlineStatsGetResults(XONLINETASK_HANDLE task, DWORD count,
                                         XONLINE_STAT_SPEC *specs,
                                         DWORD buffer_size, BYTE *buffer)
{
    return xo_object->stats_results(task, count, specs, buffer_size, buffer);
}

HRESULT __stdcall XOnlineStatsEnumerate(const XUID *user, DWORD rank,
                                        DWORD rows, DWORD leaderboard,
                                        DWORD stat_count, const WORD *stat_ids,
                                        void *event, XONLINETASK_HANDLE *task)
{
    return xo_object->stats_enumerate(user, rank, rows, leaderboard, stat_count,
                                      stat_ids, event, task);
}

HRESULT __stdcall
XOnlineStatsEnumerateGetResults(XONLINETASK_HANDLE task, DWORD row_capacity,
                                XoStatsRow *rows, DWORD stat_capacity,
                                XONLINE_STAT *stats, DWORD *total, DWORD *count,
                                DWORD buffer_size, BYTE *buffer)
{
    return xo_object->stats_enumerate_results(task, row_capacity, rows,
                                              stat_capacity, stats, total,
                                              count, buffer_size, buffer);
}
