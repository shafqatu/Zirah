// A made-up Nextcloud for Zirah's cloud-drive tests only (never in an
// image): plain WebDAV over a folder, plus the few Nextcloud pieces Zirah
// uses: Login Flow v2 (the browser's "Grant access" hands over an app
// password), share links (OCS), the bin (trashbin over WebDAV) and quota.
// One person, "alex"; the account password is "test-password".
//
//	zirah-fakecloud -root /var/tmp/cloud -addr 127.0.0.1:8080
//
// Built by mkosi/rclone/mkosi.build.chroot inside rclone's module (its go.sum
// pins golang.org/x/net); scripts/build-rclone.sh leaves it in the build VM.
package main

import (
	"context"
	"crypto/rand"
	"crypto/sha1"
	"encoding/hex"
	"encoding/json"
	"encoding/xml"
	"flag"
	"fmt"
	"html"
	"log"
	"net/http"
	"os"
	"path"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"

	"golang.org/x/net/webdav"
)

const user = "alex"
const accountPassword = "test-password"
const quotaTotal = int64(100 * 1000 * 1000 * 1000)

var (
	root, trash string
	mu          sync.Mutex
	appPasswords = map[string]bool{}
	flows        = map[string]*flow{} // by flow id
	shares       = map[int]*share{}
	nextShare    = 1
	trashed      = map[string]trashItem{} // by name in the trash folder
	base         string                    // http://host:port
)

type flow struct {
	token, id, password string
	granted, taken    bool
	started           time.Time
}

type share struct {
	ID         int    `json:"id"`
	Path       string `json:"path"`
	Token      string `json:"token"`
	URL        string `json:"url"`
	Permission int    `json:"permissions"`
	Expiration string `json:"expiration"`
	Password   bool   `json:"has_password"`
	ShareType  int    `json:"share_type"`
}

type trashItem struct {
	Original string    `json:"original"`
	Deleted  time.Time `json:"deleted"`
	Size     int64     `json:"size"`
}

func random(n int) string {
	b := make([]byte, n)
	_, _ = rand.Read(b)
	return hex.EncodeToString(b)
}

// ---- the files, with deletes going to the bin ---------------------------------

type binFS struct{ webdav.Dir }

func (f binFS) RemoveAll(ctx context.Context, name string) error {
	full := filepath.Join(root, filepath.FromSlash(path.Clean("/"+name)))
	st, err := os.Stat(full)
	if err != nil {
		return err
	}
	item := fmt.Sprintf("%s.d%d", filepath.Base(full), time.Now().UnixNano())
	if err := os.Rename(full, filepath.Join(trash, item)); err != nil {
		return err
	}
	mu.Lock()
	trashed[item] = trashItem{Original: strings.TrimPrefix(path.Clean("/"+name), "/"), Deleted: time.Now(), Size: st.Size()}
	saveTrash()
	mu.Unlock()
	return nil
}

func (f binFS) OpenFile(ctx context.Context, name string, flag int, perm os.FileMode) (webdav.File, error) {
	file, err := f.Dir.OpenFile(ctx, name, flag, perm)
	if err != nil {
		return nil, err
	}
	if path.Clean("/"+name) == "/" {
		return quotaFile{file}, nil
	}
	return file, nil
}

// The top folder answers quota questions (rclone's About)
type quotaFile struct{ webdav.File }

func (q quotaFile) DeadProps() (map[xml.Name]webdav.Property, error) {
	used := usedBytes()
	return map[xml.Name]webdav.Property{
		{Space: "DAV:", Local: "quota-used-bytes"}:      {XMLName: xml.Name{Space: "DAV:", Local: "quota-used-bytes"}, InnerXML: []byte(strconv.FormatInt(used, 10))},
		{Space: "DAV:", Local: "quota-available-bytes"}: {XMLName: xml.Name{Space: "DAV:", Local: "quota-available-bytes"}, InnerXML: []byte(strconv.FormatInt(quotaTotal-used, 10))},
	}, nil
}

func (q quotaFile) Patch([]webdav.Proppatch) ([]webdav.Propstat, error) {
	return nil, webdav.ErrNotImplemented
}

func usedBytes() int64 {
	var n int64
	_ = filepath.Walk(root, func(_ string, info os.FileInfo, err error) error {
		if err == nil && !info.IsDir() {
			n += info.Size()
		}
		return nil
	})
	return n
}

// App passwords survive a restart, as a real server's do
func saveAppPasswords() {
	b, _ := json.Marshal(appPasswords)
	_ = os.WriteFile(filepath.Join(filepath.Dir(root), "app-passwords.json"), b, 0o600)
}

func saveTrash() {
	b, _ := json.Marshal(trashed)
	_ = os.WriteFile(filepath.Join(trash, ".index.json"), b, 0o600)
}

// ---- who's asking ----------------------------------------------------------------

func authorised(r *http.Request) bool {
	u, p, ok := r.BasicAuth()
	if !ok || u != user {
		return false
	}
	mu.Lock()
	defer mu.Unlock()
	return p == accountPassword || appPasswords[p]
}

func needAuth(w http.ResponseWriter) {
	w.Header().Set("WWW-Authenticate", `Basic realm="Nextcloud"`)
	http.Error(w, "Unauthorised", http.StatusUnauthorized)
}

// ---- Login Flow v2 ---------------------------------------------------------------

func loginStart(w http.ResponseWriter, r *http.Request) {
	f := &flow{token: random(32), id: random(12), started: time.Now()}
	mu.Lock()
	flows[f.id] = f
	mu.Unlock()
	writeJSON(w, map[string]any{
		"poll":  map[string]string{"token": f.token, "endpoint": base + "/index.php/login/v2/poll"},
		"login": base + "/index.php/login/v2/flow/" + f.id,
	})
}

func loginPage(w http.ResponseWriter, r *http.Request) {
	id := path.Base(r.URL.Path)
	mu.Lock()
	f := flows[id]
	mu.Unlock()
	if f == nil {
		http.NotFound(w, r)
		return
	}
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	fmt.Fprintf(w, `<!doctype html><title>Connect to your account</title>
<h1>Connect to your account</h1><p>Zirah Files on a computer is asking for access to %s's files.</p>
<form method="post" action="/index.php/login/v2/grant"><input type="hidden" name="flow" value="%s">
<p>Password: <input type="password" name="password"></p><button id="grant">Grant access</button></form>`, user, html.EscapeString(id))
}

func loginGrant(w http.ResponseWriter, r *http.Request) {
	_ = r.ParseForm()
	mu.Lock()
	f := flows[r.Form.Get("flow")]
	ok := f != nil && r.Form.Get("password") == accountPassword
	if ok {
		f.granted = true
		f.password = random(24)
		appPasswords[f.password] = true
		saveAppPasswords()
	}
	mu.Unlock()
	if !ok {
		http.Error(w, "Wrong password", http.StatusForbidden)
		return
	}
	fmt.Fprint(w, "<!doctype html><p id=done>Account connected. You can close this window.</p>")
}

func loginPoll(w http.ResponseWriter, r *http.Request) {
	_ = r.ParseForm()
	token := r.Form.Get("token")
	mu.Lock()
	defer mu.Unlock()
	for id, f := range flows {
		if f.token != token {
			continue
		}
		if time.Since(f.started) > 20*time.Minute {
			delete(flows, id)
			break
		}
		if !f.granted || f.taken {
			break
		}
		f.taken = true
		writeJSON(w, map[string]string{"server": base, "loginName": user, "appPassword": f.password})
		return
	}
	http.NotFound(w, r)
}

func revoke(w http.ResponseWriter, r *http.Request) {
	if !authorised(r) {
		needAuth(w)
		return
	}
	_, p, _ := r.BasicAuth()
	mu.Lock()
	delete(appPasswords, p)
	saveAppPasswords()
	mu.Unlock()
	ocs(w, nil)
}

// ---- OCS: share links and quota --------------------------------------------------

func ocs(w http.ResponseWriter, data any) {
	writeJSON(w, map[string]any{"ocs": map[string]any{"meta": map[string]any{"status": "ok", "statuscode": 200, "message": "OK"}, "data": data}})
}

func sharesAPI(w http.ResponseWriter, r *http.Request) {
	if !authorised(r) {
		needAuth(w)
		return
	}
	_ = r.ParseForm()
	rest := strings.TrimPrefix(r.URL.Path, "/ocs/v2.php/apps/files_sharing/api/v1/shares")
	rest = strings.Trim(rest, "/")
	mu.Lock()
	defer mu.Unlock()
	switch {
	case r.Method == http.MethodGet && rest == "":
		want := r.Form.Get("path")
		list := []*share{}
		for _, s := range shares {
			if want == "" || s.Path == want {
				list = append(list, s)
			}
		}
		ocs(w, list)
	case r.Method == http.MethodPost && rest == "":
		p := "/" + strings.Trim(r.Form.Get("path"), "/")
		if _, err := os.Stat(filepath.Join(root, filepath.FromSlash(p))); err != nil {
			http.Error(w, `{"ocs":{"meta":{"status":"failure","statuscode":404,"message":"Wrong path, file/folder does not exist"}}}`, http.StatusNotFound)
			return
		}
		s := &share{ID: nextShare, Path: p, Token: random(8), ShareType: 3, Permission: 1}
		if v := r.Form.Get("permissions"); v != "" {
			s.Permission, _ = strconv.Atoi(v)
		}
		s.Expiration = r.Form.Get("expireDate")
		s.Password = r.Form.Get("password") != ""
		s.URL = base + "/s/" + s.Token
		shares[s.ID] = s
		nextShare++
		ocs(w, s)
	case r.Method == http.MethodDelete && rest != "":
		id, _ := strconv.Atoi(rest)
		if shares[id] == nil {
			http.NotFound(w, r)
			return
		}
		delete(shares, id)
		ocs(w, nil)
	default:
		http.Error(w, "Not here", http.StatusMethodNotAllowed)
	}
}

func userAPI(w http.ResponseWriter, r *http.Request) {
	if !authorised(r) {
		needAuth(w)
		return
	}
	used := usedBytes()
	ocs(w, map[string]any{"id": user, "displayname": "Alex Morgan", "email": "alex@example.com",
		"quota": map[string]any{"free": quotaTotal - used, "used": used, "total": quotaTotal, "relative": float64(used) * 100 / float64(quotaTotal)}})
}

func publicLink(w http.ResponseWriter, r *http.Request) {
	token := path.Base(r.URL.Path)
	mu.Lock()
	var found *share
	for _, s := range shares {
		if s.Token == token {
			found = s
		}
	}
	mu.Unlock()
	if found == nil {
		http.NotFound(w, r)
		return
	}
	http.ServeFile(w, r, filepath.Join(root, filepath.FromSlash(found.Path)))
}

// ---- the bin (trashbin over WebDAV) ------------------------------------------------

func trashbin(w http.ResponseWriter, r *http.Request) {
	if !authorised(r) {
		needAuth(w)
		return
	}
	prefix := "/remote.php/dav/trashbin/" + user + "/trash"
	rest := strings.Trim(strings.TrimPrefix(r.URL.Path, prefix), "/")
	mu.Lock()
	defer mu.Unlock()
	switch r.Method {
	case "PROPFIND":
		w.Header().Set("Content-Type", "application/xml; charset=utf-8")
		w.WriteHeader(207)
		fmt.Fprint(w, `<?xml version="1.0"?><d:multistatus xmlns:d="DAV:" xmlns:nc="http://nextcloud.org/ns">`)
		fmt.Fprintf(w, `<d:response><d:href>%s/</d:href><d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>`, prefix)
		for name, t := range trashed {
			fmt.Fprintf(w, `<d:response><d:href>%s/%s</d:href><d:propstat><d:prop><nc:trashbin-filename>%s</nc:trashbin-filename><nc:trashbin-original-location>%s</nc:trashbin-original-location><nc:trashbin-deletion-time>%d</nc:trashbin-deletion-time><d:getcontentlength>%d</d:getcontentlength></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>`,
				prefix, pathEscape(name), html.EscapeString(path.Base(t.Original)), html.EscapeString(t.Original), t.Deleted.Unix(), t.Size)
		}
		fmt.Fprint(w, `</d:multistatus>`)
	case "MOVE":
		t, ok := trashed[rest]
		if !ok {
			http.NotFound(w, r)
			return
		}
		dest := filepath.Join(root, filepath.FromSlash(t.Original))
		_ = os.MkdirAll(filepath.Dir(dest), 0o755)
		if err := os.Rename(filepath.Join(trash, rest), dest); err != nil {
			http.Error(w, err.Error(), http.StatusConflict)
			return
		}
		delete(trashed, rest)
		saveTrash()
		w.WriteHeader(http.StatusCreated)
	case "DELETE":
		if rest == "" {
			for name := range trashed {
				_ = os.RemoveAll(filepath.Join(trash, name))
				delete(trashed, name)
			}
		} else {
			if _, ok := trashed[rest]; !ok {
				http.NotFound(w, r)
				return
			}
			_ = os.RemoveAll(filepath.Join(trash, rest))
			delete(trashed, rest)
		}
		saveTrash()
		w.WriteHeader(http.StatusNoContent)
	default:
		http.Error(w, "Not here", http.StatusMethodNotAllowed)
	}
}

func pathEscape(s string) string {
	return strings.ReplaceAll(strings.ReplaceAll(s, "%", "%25"), " ", "%20")
}

func writeJSON(w http.ResponseWriter, v any) {
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(v)
}

func main() {
	addr := flag.String("addr", "127.0.0.1:8080", "where to listen")
	dir := flag.String("root", "/var/tmp/fakecloud", "the files")
	flag.Parse()
	root = filepath.Join(*dir, "files")
	trash = filepath.Join(*dir, "trash")
	_ = os.MkdirAll(root, 0o755)
	_ = os.MkdirAll(trash, 0o755)
	if b, err := os.ReadFile(filepath.Join(trash, ".index.json")); err == nil {
		_ = json.Unmarshal(b, &trashed)
	}
	if b, err := os.ReadFile(filepath.Join(*dir, "app-passwords.json")); err == nil {
		_ = json.Unmarshal(b, &appPasswords)
	}
	base = "http://" + *addr

	locks := webdav.NewMemLS()
	files := binFS{webdav.Dir(root)}
	dav := func(prefix string) http.Handler {
		h := &webdav.Handler{Prefix: prefix, FileSystem: files, LockSystem: locks,
			Logger: func(r *http.Request, err error) {
				if err != nil {
					log.Printf("%s %s: %v", r.Method, r.URL.Path, err)
				}
			}}
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if !authorised(r) {
				needAuth(w)
				return
			}
			file := filepath.Join(root, filepath.FromSlash(path.Clean("/"+strings.TrimPrefix(r.URL.Path, prefix))))
			// Nextcloud's checksum after an upload (rclone asks with PATCH)
			if r.Method == "PATCH" && r.Header.Get("X-Recalculate-Hash") != "" {
				b, err := os.ReadFile(file)
				if err != nil {
					http.NotFound(w, r)
					return
				}
				w.Header().Set("OC-Checksum", fmt.Sprintf("SHA1:%x", sha1.Sum(b)))
				w.WriteHeader(http.StatusOK)
				return
			}
			// Nextcloud keeps the time a file was changed that the client sends
			mtime := r.Header.Get("X-OC-Mtime")
			if r.Method == http.MethodPut && mtime != "" {
				w.Header().Set("X-OC-MTime", "accepted")
			}
			h.ServeHTTP(w, r)
			if r.Method == http.MethodPut && mtime != "" {
				if secs, err := strconv.ParseFloat(mtime, 64); err == nil {
					t := time.Unix(int64(secs), int64((secs-float64(int64(secs)))*1e9))
					_ = os.Chtimes(file, t, t)
				}
			}
		})
	}
	mux := http.NewServeMux()
	mux.Handle("/remote.php/dav/files/"+user+"/", dav("/remote.php/dav/files/"+user))
	mux.Handle("/remote.php/webdav/", dav("/remote.php/webdav"))
	mux.Handle("/dav/", dav("/dav"))
	mux.HandleFunc("/remote.php/dav/trashbin/", trashbin)
	mux.HandleFunc("/status.php", func(w http.ResponseWriter, r *http.Request) {
		writeJSON(w, map[string]any{"installed": true, "maintenance": false, "version": "31.0.0.0", "versionstring": "31.0.0", "productname": "Nextcloud"})
	})
	mux.HandleFunc("/index.php/login/v2", loginStart)
	mux.HandleFunc("/index.php/login/v2/flow/", loginPage)
	mux.HandleFunc("/index.php/login/v2/grant", loginGrant)
	mux.HandleFunc("/index.php/login/v2/poll", loginPoll)
	mux.HandleFunc("/ocs/v2.php/core/apppassword", revoke)
	mux.HandleFunc("/ocs/v2.php/apps/files_sharing/api/v1/shares", sharesAPI)
	mux.HandleFunc("/ocs/v2.php/apps/files_sharing/api/v1/shares/", sharesAPI)
	mux.HandleFunc("/ocs/v1.php/cloud/user", userAPI)
	mux.HandleFunc("/s/", publicLink)
	log.Printf("made-up Nextcloud on %s, files in %s", base, root)
	log.Fatal(http.ListenAndServe(*addr, mux))
}
