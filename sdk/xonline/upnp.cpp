// the UPnP task that has the router map the console's port. it parses the heads
// and the XML of the router's answers in place

#include <stdlib.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xboxkrnl/crypto.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/ip/sec.h"
#include "xnet/sock/socket.h"
#include "xnet/xnet.h"
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/io_task.h"
#include "xonline/logon.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/upnp.h"
#include "xonline/upnp/text.inc"

#define UPNP_HTTP_TIMEOUT 5000 // ms, for each state of a request
#define UPNP_THROTTLE_KIND 0xffffffff // past every service's kinds
// the most children that a parse keeps, of a service or an answer
#define XML_CHILDREN 10

// @hack spelling: PORT_SWAP swaps the bytes with shifts, though HTONS can do it
#define PORT_SWAP(port)                                                        \
    ((WORD)((((port) & 0xff) << 8) | (((port) >> 8) & 0xff)))

#define HTTP_PORT PORT_SWAP(80) // in network order

#define UPNP_HEADERS 22
// the headers a search's answer must have, as indices in upnp_header_names
#define SSDP_CACHE_CONTROL 0
#define SSDP_EXT 2
#define SSDP_LOCATION 3
#define SSDP_SERVER 4
#define SSDP_ST 5
#define SSDP_USN 6

// a head's headers, by their indices in upnp_header_names
struct XoUpnpHeaders {
    char *values[UPNP_HEADERS]; // the first of each, or null
    char *body; // the text after the head. nothing reads it
};

const char *upnp_header_names[UPNP_HEADERS] = {
    HEADER_NAME_0_TEXT,  HEADER_NAME_1_TEXT,  HEADER_NAME_2_TEXT,
    HEADER_NAME_3_TEXT,  HEADER_NAME_4_TEXT,  HEADER_NAME_5_TEXT,
    HEADER_NAME_6_TEXT,  HEADER_NAME_7_TEXT,  HEADER_NAME_8_TEXT,
    HEADER_NAME_9_TEXT,  HEADER_NAME_10_TEXT, HEADER_NAME_11_TEXT,
    HEADER_NAME_12_TEXT, HEADER_NAME_13_TEXT, HEADER_NAME_14_TEXT,
    HEADER_NAME_15_TEXT, HEADER_NAME_16_TEXT, HEADER_NAME_17_TEXT,
    HEADER_NAME_18_TEXT, HEADER_NAME_19_TEXT, HEADER_NAME_20_TEXT,
    HEADER_NAME_21_TEXT,
};

// the paths of the elements that a parse looks for: a service of a
// description, the answer to a mapping's POST, and the error of a fault
const char *upnp_service_path[8] = {
    SERVICE_PATH_0_TEXT, SERVICE_PATH_1_TEXT, SERVICE_PATH_2_TEXT,
    SERVICE_PATH_3_TEXT, SERVICE_PATH_4_TEXT, SERVICE_PATH_5_TEXT,
    SERVICE_PATH_6_TEXT, SERVICE_PATH_7_TEXT,
};

const char *upnp_mapping_answer_path[3] = {
    MAPPING_ANSWER_PATH_0_TEXT,
    MAPPING_ANSWER_PATH_1_TEXT,
    MAPPING_ANSWER_PATH_2_TEXT,
};

const char *upnp_fault_path[5] = {
    FAULT_PATH_0_TEXT, FAULT_PATH_1_TEXT, FAULT_PATH_2_TEXT,
    FAULT_PATH_3_TEXT, FAULT_PATH_4_TEXT,
};

// the last headers of a mapping's POST, by XoUpnpTask.ppp
const char *upnp_mapping_headers[2] = {
    MAPPING_HEADERS_0_TEXT,
    MAPPING_HEADERS_1_TEXT,
};

// trim spaces and tabs in place. on a nonempty string of blanks the backward
// scan continues before the start of the string
void upnp_trim(char **text)
{
    if (**text == 0) {
        return;
    }
    char *start = *text;
    char *end = start + strlen(*text) - 1;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    *text = start;
    while (*end == ' ' || *end == '\t') {
        end--;
    }
    end[1] = 0;
}

// split text, a head without its first line, into headers, in place. a line
// that begins with a blank continues the one before it, but is read as a
// header of its own too
void upnp_headers_split(char *text, XoUpnpHeaders *headers)
{
    char *end = text;
    char *line = text;
    for (;;) {
        while (*end != '\n') {
            if (*end == 0) {
                return;
            }
            end++;
        }
        headers->body = end + 1;
        if (end > text + 1 && end[-1] == '\r') {
            end[-1] = 0;
            if (strlen(line) == 0) {
                return;
            }
        } else {
            *end = 0;
        }
        if ((*line == ' ' || *line == '\t') && line >= text + 2 &&
            line[-2] == 0 && line[-1] == '\n') {
            line[-2] = ' ';
            line[-1] = ' ';
        }
        char *separator = strchr(line, ':');
        if (separator != 0) {
            *separator = 0;
            upnp_trim(&line);
            for (int i = 0; i < UPNP_HEADERS; i++) {
                if (_stricmp(upnp_header_names[i], line) == 0) {
                    if (headers->values[i] == 0) {
                        line = separator + 1;
                        upnp_trim(&line);
                        headers->values[i] = line;
                    }
                    break;
                }
            }
        }
        line = ++end;
    }
}

HRESULT CXo::upnp_task_results(XONLINETASK_HANDLE handle, WORD *port)
{
    XoUpnpTask *task = (XoUpnpTask *)handle;
    *port = task->result == XONLINETASK_S_SUCCESS ? task->mapped_port : 0;
    return task->result;
}

// the parse's callback for a service in a description. it takes the first that
// can map ports and has a type, an id and a control URL, and clears *more to
// end the parse
void CXo::upnp_on_service(XoXmlQuery *service, XoUpnpParseResult *result,
                          XoXmlElement *ancestors, BOOL *more)
{
    char *type = 0;
    char *id = 0;
    char *url = 0;
    for (DWORD i = 0; i < service->count; i++) {
        XoXmlElement *child = &service->elements[i];
        if (_stricmp(child->name, SERVICE_TYPE_ELEMENT_TEXT) == 0) {
            if (type == 0) {
                type = child->value;
            }
        } else if (_stricmp(child->name, SERVICE_ID_ELEMENT_TEXT) == 0) {
            if (id == 0) {
                id = child->value;
            }
        } else if (_stricmp(child->name, CONTROL_URL_ELEMENT_TEXT) == 0) {
            if (url == 0) {
                url = child->value;
            }
        }
    }
    if (type != 0 && id != 0 && url != 0) {
        if (_stricmp(type, IP_SERVICE_TYPE_TEXT) != 0) {
            if (_stricmp(type, PPP_SERVICE_TYPE_TEXT) != 0) {
                return;
            }
            active_logon->upnp->ppp = TRUE;
        }
        service->found = TRUE;
        *more = FALSE;
        strncpy(result->control_url, url, sizeof(result->control_url) - 1);
    }
}

// split text, an element's attributes, into names and values, in place. *count
// gets their number, capacity at most. a quote after a backslash doesn't end a
// value, and the backslash stays in it
void CXo::upnp_attributes_split(char *text, char **names, char **values,
                                DWORD capacity, DWORD *count)
{
    BOOL in_value = FALSE;
    BOOL quoted = FALSE;
    BOOL empty = FALSE;
    *count = 0;
    char *token = text;
    char *at = text;
    char *end = text + strlen(text);
    if (text == end) {
        return;
    }
    for (; at <= end; at++) {
        switch (*at) {
        case '=':
            if (!quoted && !in_value) {
                *at = 0;
                names[*count] = token;
                token = at + 1;
                in_value = TRUE;
            }
            break;
        case '"':
            if (at == text || at[-1] != '\\') {
                if (quoted) {
                    quoted = FALSE;
                    *at = 0;
                } else {
                    quoted = TRUE;
                    if (at == token) {
                        token++;
                    }
                }
            }
            break;
        case 0:
        case '\t':
        case '\n':
        case '\r':
        case ' ':
            if (!quoted || *at == 0) {
                *at = 0;
                if (in_value) {
                    values[*count] = token;
                    in_value = FALSE;
                } else if (at == token) {
                    empty = TRUE;
                } else {
                    names[*count] = token;
                    values[*count] = at;
                }
                token = at + 1;
                if (empty) {
                    empty = FALSE;
                } else {
                    (*count)++;
                    if (*count >= capacity) {
                        at = end;
                    }
                }
            }
            break;
        }
    }
}

// the length of an attribute's name up to the prefix that it declares
#define NAMESPACE_DECLARATION_LENGTH (sizeof(NAMESPACE_DECLARATION_TEXT) - 1)

// strip a declared namespace prefix from name. check the element first, then
// its ancestors from nearest to farthest. keep the whole name if no prefix is
// found
char *CXo::upnp_local_name(char *name, XoXmlElement *ancestors,
                           XoXmlElement *element, DWORD depth)
{
    char *result;
    BOOL found = FALSE;
    DWORD value_length;
    DWORD i;
    if (element != 0) {
        for (i = 0; i < element->attribute_count; i++) {
            DWORD length = strlen(element->attribute_names[i]);
            if (length >= NAMESPACE_DECLARATION_LENGTH + 1 &&
                _strnicmp(element->attribute_names[i],
                          NAMESPACE_DECLARATION_TEXT,
                          NAMESPACE_DECLARATION_LENGTH) == 0) {
                length -= NAMESPACE_DECLARATION_LENGTH;
                // @bug logic: a name that begins with the prefix's letters,
                // with no colon after them, loses them too, and may then match
                // a name it isn't. the ancestors' search does the same
                value_length = strlen(element->attribute_values[i]);
                if (value_length != 0 &&
                    _strnicmp(name,
                              element->attribute_names[i] +
                                  NAMESPACE_DECLARATION_LENGTH,
                              length) == 0) {
                    result = name + length;
                    found = TRUE;
                    break;
                }
            }
        }
    }
    if (found) {
        if (*result == ':') {
            result++;
        }
    } else {
        DWORD current = depth;
        while (current > 0) {
            current--;
            for (i = 0; i < ancestors[current].attribute_count; i++) {
                DWORD length = strlen(ancestors[current].attribute_names[i]);
                if (length >= NAMESPACE_DECLARATION_LENGTH + 1 &&
                    _strnicmp(ancestors[current].attribute_names[i],
                              NAMESPACE_DECLARATION_TEXT,
                              NAMESPACE_DECLARATION_LENGTH) == 0) {
                    length -= NAMESPACE_DECLARATION_LENGTH;
                    value_length =
                        strlen(ancestors[current].attribute_values[i]);
                    if (value_length != 0 &&
                        _strnicmp(name,
                                  ancestors[current].attribute_names[i] +
                                      NAMESPACE_DECLARATION_LENGTH,
                                  length) == 0) {
                        result = name + length;
                        if (*result == ':') {
                            result++;
                        }
                        return result;
                    }
                }
            }
        }
        result = name;
    }
    return result;
}

// return whether an element's name is wanted, with its prefix or without
BOOL CXo::upnp_name_is(char *name, const char *wanted, XoXmlElement *ancestors,
                       XoXmlElement *element, DWORD depth)
{
    if (_stricmp(name, wanted) == 0) {
        return TRUE;
    }
    char *local = upnp_local_name(name, ancestors, element, depth);
    if (local > name) {
        return _stricmp(local, wanted) == 0;
    }
    return FALSE;
}

#define HTTP_SCHEME_LENGTH (sizeof(HTTP_SCHEME_TEXT) - 1)

// split url, an HTTP URL or a path from /, into *address and *path, which
// points into url. a path takes the default address and port, in network order.
// it returns XO_E_UPNP_FAILED for any other URL, or for a host of 0
HRESULT CXo::upnp_url_parse(char *url, DWORD *default_address,
                            WORD default_port, sockaddr_in *address,
                            char **path)
{
    char *at;
    char *host;
    BOOL terminated = FALSE;
    BOOL relative = FALSE;
    char saved;
    HRESULT hr;
    memset(address, 0, sizeof(*address));
    address->sin_family = AF_INET;
    address->sin_port = HTTP_PORT;
    *path = 0;
    if (_strnicmp(url, HTTP_SCHEME_TEXT, HTTP_SCHEME_LENGTH) == 0) {
        at = url + HTTP_SCHEME_LENGTH;
        // @bug memory: for a url that is the scheme alone, the scan starts past
        // its zero, and reads and writes what follows
        host = at++;
    } else if (*url == '/') {
        host = url;
        at = url;
        relative = TRUE;
    } else {
        hr = XO_E_UPNP_FAILED;
        goto done;
    }
    while (*at != 0) {
        if (*at == '/' || *at == '?' || *at == '=' || *at == '#') {
            break;
        }
        if (*at == ':') {
            char *end = at + 1;
            while (*end >= '0' && *end <= '9') {
                end++;
            }
            saved = *end;
            *end = 0;
            address->sin_port = HTONS((WORD)atoi(at + 1));
            *end = saved;
            *path = end;
            break;
        }
        at++;
    }
    if (*path == 0) {
        *path = at;
    }
    if (relative) {
        address->sin_addr.s_addr = *default_address;
        address->sin_port = default_port;
    } else {
        saved = *at;
        *at = 0;
        terminated = TRUE;
        address->sin_addr.s_addr = inet_addr(host);
        if (address->sin_addr.s_addr == 0) {
            hr = XO_E_UPNP_FAILED;
            goto done;
        }
    }
    hr = S_OK;
done:
    if (terminated) {
        *at = saved;
    }
    return hr;
}

static inline int upnp_send_to(SOCKET socket, WSABUF *buffer, DWORD *sent,
                               const sockaddr_in *address,
                               WSAOVERLAPPED *overlapped)
{
    return WSASendTo(socket, buffer, 1, sent, 0, (const sockaddr *)address,
                     sizeof(*address), overlapped, 0);
}

#define SSDP_PORT PORT_SWAP(1900) // in network order
#define UPNP_SEARCH_WAIT 1000 // ms

// search for both kinds of service. the timer ends the nth search n seconds
// after the task's start
HRESULT CXo::upnp_search(XoUpnpTask *task)
{
    HRESULT hr = S_OK;
    sockaddr_in address;
    DWORD sent;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = inet_addr(SSDP_ADDRESS_TEXT);
    task->overlapped.hEvent = task->context.event;
    // @hack spelling: address.sin_port is set after task->overlapped.hEvent,
    // though it can sit with the other address fields
    address.sin_port = SSDP_PORT;
    char *text = IP_SEARCH_TEXT;
    WSABUF buffer;
    task->request_length = strlen(text);
    buffer.len = task->request_length;
    buffer.buf = text;
    if (upnp_send_to(task->socket, &buffer, &sent, &address,
                     &task->overlapped) == SOCKET_ERROR) {
        hr = XO_E_UPNP_NETWORK;
    } else {
        text = PPP_SEARCH_TEXT;
        task->request_length = strlen(text);
        buffer.len = task->request_length;
        buffer.buf = text;
        if (upnp_send_to(task->socket, &buffer, &sent, &address,
                         &task->overlapped) == SOCKET_ERROR) {
            hr = XO_E_UPNP_NETWORK;
        } else {
            task->deadline =
                (task->attempts + 1) * UPNP_SEARCH_WAIT + task->start_time;
            DWORD now = GetTickCount();
            xnet_event_timer_set(&task->timer, task->context.event,
                                 now < task->deadline ? task->deadline - now
                                                      : 1);
        }
    }
    return hr;
}

// take the description's path and port from a search's answer. it returns
// XO_E_UPNP_FAILED for an answer of no use. the location must be on the
// gateway, but one whose host is a name passes too, and the gateway is asked
// for it
HRESULT CXo::upnp_search_answer_read(XoUpnpTask *task)
{
    char *response = task->response;
    // @hack type: compare the DWORD as a signed value despite its unsigned type
    if ((int)task->response_length >= (int)sizeof(task->response)) {
        return XO_E_UPNP_FAILED;
    }
    response[task->response_length] = 0;
    char *token = strtok(response, VERSION_END_TEXT);
    if (token == 0) {
        return XO_E_UPNP_FAILED;
    }
    if (_stricmp(token, HTTP11_VERSION_TEXT) != 0 &&
        _stricmp(token, HTTP10_VERSION_TEXT) != 0) {
        return XO_E_UPNP_FAILED;
    }
    token = strtok(0, STATUS_END_TEXT);
    if (token == 0) {
        return XO_E_UPNP_FAILED;
    }
    if (_stricmp(token, OK_STATUS_TEXT) != 0) {
        return XO_E_UPNP_FAILED;
    }
    token = strtok(0, REASON_END_TEXT);
    if (token == 0) {
        return XO_E_UPNP_FAILED;
    }
    if (_stricmp(token, OK_REASON_TEXT) != 0) {
        return XO_E_UPNP_FAILED;
    }
    XoUpnpHeaders headers;
    memset(&headers, 0, sizeof(headers));
    // @bug memory: skip two bytes after the reason phrase for CRLF. if the
    // response ends at the reason phrase, the header scan starts beyond the
    // terminator in stale data or past the buffer
    upnp_headers_split(token + strlen(token) + 2, &headers);
    if (headers.values[SSDP_CACHE_CONTROL] == 0 ||
        headers.values[SSDP_EXT] == 0 || headers.values[SSDP_LOCATION] == 0 ||
        headers.values[SSDP_SERVER] == 0 || headers.values[SSDP_ST] == 0 ||
        headers.values[SSDP_USN] == 0) {
        return XO_E_UPNP_FAILED;
    }
    if (_stricmp(headers.values[SSDP_ST], IP_SERVICE_TYPE_TEXT) != 0 &&
        _stricmp(headers.values[SSDP_ST], PPP_SERVICE_TYPE_TEXT) != 0) {
        return XO_E_UPNP_FAILED;
    }
    sockaddr_in address;
    char *path;
    HRESULT hr = upnp_url_parse(headers.values[SSDP_LOCATION], &task->gateway,
                                HTTP_PORT, &address, &path);
    if (hr < 0) {
        return hr;
    }
    if ((address.sin_addr.s_addr != INADDR_NONE &&
         address.sin_addr.s_addr != task->gateway) ||
        address.sin_port == 0 ||
        strlen(path) >= sizeof(task->description_path)) {
        return XO_E_UPNP_FAILED;
    }
    lstrcpynA(task->description_path, path, sizeof(task->description_path));
    task->description_port = NTOHS(address.sin_port);
    return S_OK;
}

// write the SOAP body that asks to have port, for UDP, mapped to the same port
// of the console's address
void CXo::upnp_mapping_request_build(XoUpnpTask *task, WORD port)
{
    XnNetworkStatus status;
    xnet_get_network_status(&status);
    const BYTE *address = (const BYTE *)&status.addr;
    const char *service =
        task->ppp ? PPP_SERVICE_TYPE_TEXT : IP_SERVICE_TYPE_TEXT;
    task->request_length = xo_snprintf(
        task->request, sizeof(task->request), MAPPING_REQUEST_FORMAT_TEXT,
        service, port, port, address[0], address[1], address[2], address[3],
        address[0], address[1], address[2], address[3], port, port);
}

void CXo::upnp_task_close(XONLINETASK_HANDLE handle)
{
    XoUpnpTask *task = (XoUpnpTask *)handle;
    xnet_event_timer_set(&task->timer, 0, INFINITE);
    if (task->socket != INVALID_SOCKET) {
        closesocket(task->socket);
    }
    http_cleanup(&task->http.request);
}

// UPnP's code for a port that another client has
#define UPNP_CONFLICT_IN_MAPPING_ENTRY 718

// the parse's callback for an answer to a mapping, or for a fault's error. it
// sets result's hr, and clears *more to end the parse
void CXo::upnp_on_mapping_answer(XoXmlQuery *answer, XoUpnpParseResult *result,
                                 XoXmlElement *ancestors, BOOL *more)
{
    char *code = 0;
    char *description = 0;
    for (DWORD i = 0; i < answer->count; i++) {
        XoXmlElement *child = &answer->elements[i];
        if (upnp_name_is(child->name, ERROR_CODE_ELEMENT_TEXT, ancestors, child,
                         answer->depth)) {
            if (code == 0) {
                code = child->value;
            }
        } else if (upnp_name_is(child->name, ERROR_DESCRIPTION_ELEMENT_TEXT,
                                ancestors, child, answer->depth)) {
            if (description == 0) {
                description = child->value;
            }
        }
    }
    if (result->status == XO_HTTP_STATUS_OK) {
        result->hr = S_OK;
    } else if (code != 0 && description != 0) {
        result->hr = atoi(code) == UPNP_CONFLICT_IN_MAPPING_ENTRY
                         ? XO_E_UPNP_PORT_IN_USE
                         : XO_E_UPNP_FAILED;
    } else {
        result->hr = XO_E_UPNP_FAILED;
    }
    answer->found = TRUE;
    *more = FALSE;
}

#define XML_DEPTH 15 // the most elements open at once

// parse text, XML, in place. the callback gets each element at query's path as
// it closes, with its children in query's elements. text that is malformed or
// too deep sets result's hr to XO_E_UPNP_FAILED
void CXo::upnp_xml_parse(char *text, XoXmlQuery *query,
                         XoUpnpParseResult *result)
{
    XoXmlElement ancestors[XML_DEPTH];
    DWORD depth = 0;
    BOOL matched = FALSE;
    BOOL self_closing = FALSE;
    char *tag = 0;
    for (char *at = text; *at != 0; at++) {
        switch (*at) {
        case '<':
            if (tag != 0) {
                goto bad;
            }
            tag = at + 1;
            *at = 0;
            if (*tag == 0) {
                goto bad;
            }
            break;
        case '>':
            if (tag == 0) {
                goto bad;
            }
            *at = 0;
            if (*tag == '/') {
                tag++;
                if (depth == 0 || strcmp(tag, ancestors[depth - 1].name) != 0) {
                    goto bad;
                }
            } else {
                if (at[-1] == '/') {
                    at[-1] = 0;
                    self_closing = TRUE;
                }
                if (depth >= XML_DEPTH) {
                    goto bad;
                }
                ancestors[depth].name = tag;
                while (*tag != 0) {
                    tag++;
                    if (*tag == ' ' || *tag == '\t' || *tag == '\r' ||
                        *tag == '\n') {
                        *tag++ = 0;
                        break;
                    }
                }
                ancestors[depth].value = tag + strlen(tag) + 1;
                upnp_attributes_split(tag, ancestors[depth].attribute_names,
                                      ancestors[depth].attribute_values,
                                      XO_XML_ATTRIBUTES,
                                      &ancestors[depth].attribute_count);
                if (_stricmp(ancestors[depth].name, XML_DECLARATION_TEXT) !=
                    0) {
                    depth++;
                    if (depth == query->depth) {
                        DWORD i;
                        for (i = 0; i < depth; i++) {
                            if (!upnp_name_is(ancestors[i].name, query->path[i],
                                              ancestors, 0, i + 1)) {
                                break;
                            }
                        }
                        if (i == depth) {
                            matched = TRUE;
                        }
                    }
                }
                // @hack spelling: goto tag_done replaces a clear of tag
                // followed by break
                if (!self_closing) {
                    goto tag_done;
                }
                self_closing = FALSE;
            }
            if (matched) {
                switch (depth - query->depth) {
                case 1:
                    if (query->count < query->capacity) {
                        XoXmlElement *child = &query->elements[query->count];
                        // @bug logic: for a self-closing child, tag already
                        // points at the first attribute name. callbacks looking
                        // for the child's name miss it
                        child->name = tag;
                        child->attribute_count =
                            ancestors[depth - 1].attribute_count;
                        if (child->attribute_count > 0) {
                            memcpy(child->attribute_names,
                                   ancestors[depth - 1].attribute_names,
                                   child->attribute_count * sizeof(char *));
                            memcpy(child->attribute_values,
                                   ancestors[depth - 1].attribute_values,
                                   child->attribute_count * sizeof(char *));
                        }
                        child->value = ancestors[depth - 1].value;
                        query->count++;
                    }
                    break;
                case 0:
                    // a callback clears matched to end the parse
                    if (result->is_description) {
                        upnp_on_service(query, result, ancestors, &matched);
                    } else {
                        upnp_on_mapping_answer(query, result, ancestors,
                                               &matched);
                    }
                    if (!matched) {
                        return;
                    }
                    matched = FALSE;
                    query->count = 0;
                    break;
                }
            }
            // @bug logic: a declaration ending in /> reaches this branch
            // without opening an element. at the top level, depth wraps. the
            // next open tag fails to parse and a closing tag reads before
            // ancestors
            depth--;
        tag_done:
            tag = 0;
            break;
        }
    }
    return;
bad:
    result->hr = XO_E_UPNP_FAILED;
}

// the ports that upnp_port_next picks from, once the default is refused
#define UPNP_PORT_FIRST 5000
#define UPNP_PORT_COUNT 43391
#define UPNP_PORT_STEP_BITS 0x7fff // of a digest's first word

// set mapped_port to the attempts-th port of a sequence, not counting the port
// that the logon asked for. the sequence starts at XNet's default secure port,
// and its step is made from the console's Ethernet address
void CXo::upnp_port_next(XoUpnpTask *task)
{
    XNADDR address;
    BYTE sha[XC_SHA_CONTEXT_SIZE];
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    XNetGetTitleXnAddr(&address);
    XcSHAInit(sha);
    XcSHAUpdate(sha, address.abEnet, sizeof(address.abEnet));
    XcSHAFinal(sha, digest);
    DWORD count = task->attempts;
    DWORD port = PORT_SWAP(XNET_PORT_SECURE_DEFAULT);
    DWORD step = (*(DWORD *)digest & UPNP_PORT_STEP_BITS) + 1;
    while ((count -= (port != task->port)) != 0) {
        if (port >= UPNP_PORT_FIRST) {
            port -= UPNP_PORT_FIRST;
        }
        port = (port + step) % UPNP_PORT_COUNT + UPNP_PORT_FIRST;
    }
    task->mapped_port = (WORD)port;
}

// take the path and port of the service's control URL from the description. a
// URL that upnp_url_parse refuses is taken whole as a path. it returns
// XO_E_UPNP_FAILED without a service that can map ports, or for a URL off the
// gateway
HRESULT CXo::upnp_description_read(XoUpnpTask *task)
{
    XoUpnpParseResult result;
    XoXmlElement elements[XML_CHILDREN];
    XoXmlQuery query;
    memset(&result, 0, sizeof(result));
    memset(elements, 0, sizeof(elements));
    memset(&query, 0, sizeof(query));
    result.is_description = TRUE;
    query.path = upnp_service_path;
    query.depth = sizeof(upnp_service_path) / sizeof(upnp_service_path[0]);
    query.elements = elements;
    query.capacity = XML_CHILDREN;
    upnp_xml_parse(task->response, &query, &result);
    char *path;
    if (result.hr == S_OK) {
        sockaddr_in address;
        HRESULT hr =
            upnp_url_parse(result.control_url, &task->gateway,
                           PORT_SWAP(task->description_port), &address, &path);
        if (hr == S_OK) {
            if (address.sin_port == 0) {
                result.hr = XO_E_UPNP_FAILED;
            } else {
                task->control_port = NTOHS(address.sin_port);
                // @hack redundant: result.hr tested again
                if (result.hr == S_OK &&
                    address.sin_addr.s_addr != task->gateway) {
                    result.hr = XO_E_UPNP_FAILED;
                }
            }
        } else {
            path = result.control_url;
            task->control_port = task->description_port;
        }
    }
    if (result.hr != S_OK) {
        return result.hr;
    }
    if (*path == 0 || strlen(path) >= sizeof(task->control_path)) {
        return XO_E_UPNP_FAILED;
    }
    lstrcpynA(task->control_path, path, sizeof(task->control_path));
    return S_OK;
}

// read the answer to the mapping's POST, or for a status other than
// XO_HTTP_STATUS_OK the fault. it returns S_OK, XO_E_UPNP_PORT_IN_USE or
// XO_E_UPNP_FAILED
HRESULT CXo::upnp_mapping_answer_read(XoUpnpTask *task, DWORD status)
{
    XoUpnpParseResult result;
    XoXmlElement elements[XML_CHILDREN];
    XoXmlQuery query;
    memset(&result, 0, sizeof(result));
    memset(elements, 0, sizeof(elements));
    result.status = status;
    memset(&query, 0, sizeof(query));
    if (status == XO_HTTP_STATUS_OK) {
        query.path = upnp_mapping_answer_path;
        query.depth = sizeof(upnp_mapping_answer_path) /
                      sizeof(upnp_mapping_answer_path[0]);
    } else {
        query.path = upnp_fault_path;
        query.depth = sizeof(upnp_fault_path) / sizeof(upnp_fault_path[0]);
    }
    query.elements = elements;
    query.capacity = XML_CHILDREN;
    upnp_xml_parse(task->response, &query, &result);
    if (!query.found) {
        result.hr = XO_E_UPNP_FAILED;
    }
    return result.hr;
}

#define UPNP_SEARCHES 6 // before XO_E_UPNP_NO_ROUTER
// allowed port-in-use replies before the next one fails the task
#define UPNP_PORTS_IN_USE_MOST 5
#define UPNP_GET_FLAGS                                                         \
    (XO_HTTP_INSECURE | XO_HTTP_GET_NO_CONTENT_TYPE | XO_HTTP_GET_NO_HOST |    \
     XO_HTTP_NO_LENGTH | XO_HTTP_SHUTDOWN_SEND)
#define UPNP_POST_FLAGS                                                        \
    (XO_HTTP_INSECURE | XO_HTTP_POST_NO_CONTENT_TYPE | XO_HTTP_POST_HTTP11 |   \
     XO_HTTP_NO_LENGTH | XO_HTTP_SHUTDOWN_SEND)

static __forceinline HRESULT upnp_mapping_post(CXo *xo, XoUpnpTask *task)
{
    XoServiceTarget target;
    memset(&target, 0, sizeof(target));
    target.info.dwServiceID = XO_HTTP_SERVICE_NONE;
    target.info.serviceIP = task->gateway;
    target.info.wServicePort = task->control_port;
    target.flags = UPNP_POST_FLAGS;
    memset(&task->http, 0, sizeof(task->http));
    const char *service =
        task->ppp ? upnp_mapping_headers[1] : upnp_mapping_headers[0];
    char headers[0x100];
    BYTE *address = (BYTE *)&task->gateway;
    int length = xo_snprintf(
        headers, sizeof(headers), MAPPING_HEADERS_FORMAT_TEXT, address[0],
        address[1], address[2], address[3], task->control_port, service);
    return xo->http_memory_post_start(
        XO_HTTP_SERVICE_NONE, UPNP_THROTTLE_KIND, task->control_path,
        (BYTE *)task->response, sizeof(task->response), headers, length,
        task->request, task->request_length, UPNP_HTTP_TIMEOUT,
        task->context.event, &task->http, &target, 0);
}

HRESULT CXo::upnp_task_continue(XONLINETASK_HANDLE handle)
{
    XoUpnpTask *task = (XoUpnpTask *)handle;
    HRESULT hr;
    DWORD status;
    ULARGE_INTEGER received;
    // @hack redundant: nothing reads the length requested here. the
    // argument can be 0
    ULONGLONG content_length;
    switch (task->state) {
    case XO_UPNP_START:
        task->socket = socket(AF_INET, SOCK_DGRAM, 0);
        if (task->socket == INVALID_SOCKET) {
            task->result = XO_E_UPNP_NETWORK;
            break;
        }
        // the option takes only the object as its value
        setsockopt(task->socket, SOL_SOCKET, SO_XNET_INSECURE,
                   (const char *)this, sizeof(DWORD));
        task->receive_buffer.len = sizeof(task->response);
        task->receive_buffer.buf = task->response;
        socket_task_transfer_init(task->socket, &task->receive_buffer, 1, 0,
                                  task->context.event, &task->receive_task);
        hr = upnp_search(task);
        if (hr < 0) {
            goto failed_with_hr;
        }
        // @hack spelling: exit the switch with goto complete instead of break
        if (socket_task_transfer(&task->receive_task, FALSE) < 0) {
            task->result = XO_E_UPNP_NETWORK;
            goto complete;
        }
        task->state = XO_UPNP_SEARCHING;
        // fall through
    case XO_UPNP_SEARCHING:
        hr = task_continue(&task->receive_task.context);
        if (hr == XONLINETASK_S_SUCCESS) {
            task->response_length = 0;
            socket_task_results(&task->receive_task, &task->response_length, 0,
                                0);
            hr = XO_E_UPNP_FAILED;
            if (task->response_length < sizeof(task->response)) {
                task->response[task->response_length] = 0;
                hr = upnp_search_answer_read(task);
            }
            if (hr == XO_E_UPNP_FAILED) {
                if (socket_task_transfer(&task->receive_task, FALSE) < 0) {
                    task->result = XO_E_UPNP_NETWORK;
                    goto complete;
                }
                break;
            }
            if (hr < 0) {
                goto failed_with_hr;
            }
            XoHttpTask *http = &task->http.request;
            memset(&task->http, 0, sizeof(task->http));
            char headers[0x80];
            BYTE *address = (BYTE *)&task->gateway;
            int length = xo_snprintf(headers, sizeof(headers),
                                     DESCRIPTION_HEADERS_FORMAT_TEXT,
                                     address[0], address[1], address[2],
                                     address[3], task->description_port);
            http->buffer = task->response;
            http->buffer_size = sizeof(task->response);
            task_context_init(&http->context);
            http->context.event = task->context.event;
            http->service.dwServiceID = XO_HTTP_SERVICE_NONE;
            // @hack redundant: result, error and throttle_delay, already 0
            http->result = S_OK;
            http->error = S_OK;
            http->service.serviceIP = task->gateway;
            http->service.wServicePort = task->description_port;
            http->throttle_kind = UPNP_THROTTLE_KIND;
            http->throttle_delay = 0;
            http->flags = UPNP_GET_FLAGS;
            http->timeout = UPNP_HTTP_TIMEOUT;
            XoHttpGetCallbacks *callbacks = &http->get;
            // @hack redundant: callbacks and tasks that are null already
            callbacks->on_close = 0;
            callbacks->on_task = 0;
            callbacks->before = 0;
            callbacks->during = 0;
            callbacks->after = 0;
            callbacks->on_header = &CXo::http_get_check_header;
            callbacks->wants_during = &CXo::http_header_ignore;
            callbacks->is_incomplete = &CXo::http_get_is_incomplete;
            LARGE_INTEGER start;
            start.u.LowPart = 0;
            start.u.HighPart = 0;
            if (http_get(task->description_path, headers, length, 0,
                         start.QuadPart, http) < 0) {
                goto failed;
            }
            task->state = XO_UPNP_DESCRIBING;
        } else {
            if (hr < 0) {
                task->result = XO_E_UPNP_NETWORK;
                goto complete;
            }
            // @bug arithmetic: within seconds of GetTickCount's wrap, every
            // 49.7 days, deadline wraps and this test holds at once. the
            // searches then end before an answer can come
            if (GetTickCount() >= task->deadline) {
                task->attempts++;
                if (task->attempts >= UPNP_SEARCHES) {
                    task->result = XO_E_UPNP_NO_ROUTER;
                } else {
                    hr = upnp_search(task);
                    if (hr < 0) {
                        goto failed_with_hr;
                    }
                }
            }
        }
        break;
    case XO_UPNP_DESCRIBING:
        hr = task_continue(&task->http.request.context);
        if (hr == XONLINETASK_S_SUCCESS) {
            hr = http_results(&task->http.request.context, 0, 0,
                              &received.QuadPart, &content_length, &status, 0);
            http_cleanup(&task->http.request);
            if (hr < 0) {
                goto failed;
            }
            task->response_length = received.LowPart;
            if (task->response_length >= sizeof(task->response)) {
                goto failed;
            }
            task->response[task->response_length] = 0;
            if (status != XO_HTTP_STATUS_OK ||
                upnp_description_read(task) < 0) {
                goto failed;
            }
            task->attempts = 0;
            upnp_mapping_request_build(task, task->mapped_port);
            if (upnp_mapping_post(this, task) < 0) {
                goto failed;
            }
            task->state = XO_UPNP_MAPPING;
        } else if (hr < 0) {
            http_cleanup(&task->http.request);
            task->result = XO_E_UPNP_NETWORK;
            goto complete;
        }
        break;
    case XO_UPNP_MAPPING:
        hr = task_continue(&task->http.request.context);
        // a fault comes with a status that fails the POST, so its answer is
        // read all the same
        if (hr != XONLINETASK_S_SUCCESS && hr >= 0) {
            break;
        }
        // @hack redundant: a store that http_results replaces
        received.LowPart = 0;
        http_results(&task->http.request.context, 0, 0, &received.QuadPart,
                     &content_length, &status, 0);
        http_cleanup(&task->http.request);
        task->response_length = received.LowPart;
        if (task->response_length == 0 ||
            task->response_length >= sizeof(task->response)) {
            goto failed;
        }
        task->response[task->response_length] = 0;
        hr = upnp_mapping_answer_read(task, status);
        if (hr == XO_E_UPNP_PORT_IN_USE) {
            task->attempts++;
            if (task->attempts > UPNP_PORTS_IN_USE_MOST) {
                goto failed;
            }
            upnp_port_next(task);
            upnp_mapping_request_build(task, task->mapped_port);
            if (upnp_mapping_post(this, task) >= 0) {
                break;
            }
            goto failed;
        } else {
            if (hr < 0) {
                goto failed;
            }
            task->result = XONLINETASK_S_SUCCESS;
            // @hack redundant: the state, which the code at complete sets
            task->state = XO_UPNP_DONE;
        }
        break;
    }
    goto complete;
failed:
    task->result = XO_E_UPNP_FAILED;
    goto complete;
failed_with_hr:
    task->result = hr;
complete:
    if (task->result != XONLINETASK_S_RUNNING) {
        if (task->result == XONLINETASK_S_SUCCESS) {
            active_logon->upnp_mapping = XO_STAGE_DONE;
        } else {
            active_logon->upnp_mapping = XO_STAGE_FAILED;
        }
        task->state = XO_UPNP_DONE;
    }
    return task->result;
}

HRESULT CXo::upnp_task_start(DWORD gateway, WORD port, void *event,
                             XoUpnpTask *task)
{
    task_context_init(&task->context);
    task->context.event = event;
    task->context.continue_task = &CXo::upnp_task_continue;
    task->context.close_task = &CXo::upnp_task_close;
    task->gateway = gateway;
    task->port = port;
    task->mapped_port = port;
    task->start_time = GetTickCount();
    task->result = XONLINETASK_S_RUNNING;
    active_logon->upnp_mapping = XO_STAGE_STARTED;
    upnp_task_continue(&task->context);
    return S_OK;
}
