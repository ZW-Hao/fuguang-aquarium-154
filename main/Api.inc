// SPDX-License-Identifier: MIT
template<size_t N>
bool header(httpd_req_t* req,const char* key,char (&value)[N]) {
    if (httpd_req_get_hdr_value_len(req,key)>=N) return false;
    auto err=httpd_req_get_hdr_value_str(req,key,value,N);
    return err==ESP_OK || err==ESP_ERR_NOT_FOUND;
}
esp_err_t reject(httpd_req_t* req,int code,const char* message) {
    const char* status=code==401 ? "401 Unauthorized" : code==429 ? "429 Too Many Requests" :
                       code==403 ? "403 Forbidden" : code==409 ? "409 Conflict" :
                       code==503 ? "503 Service Unavailable" : "400 Bad Request";
    char data[192];
    snprintf(data,sizeof(data),"{\"error\":\"%s\"}",message);
    httpd_resp_set_status(req,status);
    httpd_resp_set_hdr(req,"Connection","close");
    httpd_resp_sendstr(req,data);
    return ESP_FAIL; // close any connection with an unread/partial body
}
#include "LanServer.inc"
esp_err_t handle(httpd_req_t* req) {
    char type[64]{},auth[40]{};
    bool write=req->method==HTTP_POST;
    httpd_resp_set_type(req,"application/json; charset=utf-8");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(req,"Cross-Origin-Resource-Policy","same-origin");
    httpd_resp_set_hdr(req,"Referrer-Policy","no-referrer");
    auto gate=inspectRequest(req);
    const bool home=gate.path==lan::Path::Station;
    const bool pairingPost=write && !strcmp(req->uri,"/api/pair");
    const bool root=!write && !strcmp(req->uri,"/");
    if (gate.path==lan::Path::Invalid || !header(req,"Content-Type",type) ||
        !header(req,"X-FG-Token",auth) || (write && !lan::json(type)))
        return reject(req,403,"请使用设备屏幕显示的地址。");
    if (pairingPost && !home) return reject(req,403,"请在家庭 Wi-Fi 下配对。");
    if (!gate.authorized() && !root && !pairingPost)
        return reject(req,401,"请在设备上重新配对。");
    if (home && lan::setupOnly(req->uri)) return reject(req,403,"请通过设备热点更改网络。");
    if (!write && !strcmp(req->uri,"/")) {
        httpd_resp_set_type(req,"text/html; charset=utf-8");
        httpd_resp_set_hdr(req,"Content-Security-Policy",
           "default-src 'none'; img-src 'self' data:; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; form-action 'none'; base-uri 'none'");
        if (!gate.authorized()) return httpd_resp_send(req,pairStart,pairEnd-pairStart);
        opened.store(true);
        return httpd_resp_send(req,html,htmlEnd-html);
    }
    if (!write && !strcmp(req->uri,"/fish.png")) {
        httpd_resp_set_type(req,"image/png");
        return httpd_resp_send(req,picture,pictureEnd-picture);
    }
    char body[maxBody+1]{};
    size_t used=0;
    if (write) {
        if (!req->content_len || req->content_len>maxBody || (!pairingPost && strcmp(auth,settings.token)))
            return reject(req,403,"请求无效，请重新打开页面。");
        while (used<req->content_len) {
            int n=httpd_req_recv(req,body+used,req->content_len-used);
            if (n<=0) return reject(req,400,"接收不完整，请重试。");
            used+=n;
        }
    } else if (strcmp(req->uri,"/api/state")) return reject(req,400,"无效请求。");
    if (pairingPost) return login(req,body,used);
    if (write && !strcmp(req->uri,"/api/scan")) {
        char out[Nearby::bytes];
        Reply status;
        {
            Lock l(access);
            status=nearby.request(settings,body,used,nowMs(),out);
        }
        if (status.status!=200) return reject(req,status.status,status.error);
        return httpd_resp_sendstr(req,out);
    }
    if (write && !strcmp(req->uri,"/api/logout")) {
        if (!home || used!=2 || memcmp(body,"{}",2)) return reject(req,403,"请求无效。");
        return logout(req,gate.slot);
    }
    char result[1024];
    Reply r{200,nullptr};
    {
        Lock l(access);
        if (write) {
            r=update(settings,board,req->uri,auth,body,used);
            if (r.status==200) hue.store(settings.hue);
        }
        if (r.status==200 && !encodeState(settings,result,sizeof(result),home)) r={503,"读取状态失败。"};
    }
    if (r.status!=200) return reject(req,r.status,r.error);
    return httpd_resp_sendstr(req,result);
}
