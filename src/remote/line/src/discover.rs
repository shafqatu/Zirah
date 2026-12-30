//! Finding Zirahs on this network (mDNS, `_zirah-remote._udp`): the Zirah
//! says its name, the short id of its key and its port, only while Zirah
//! Remote is on and set to take this network; the app lists what it hears.
use mdns_sd::{ServiceDaemon, ServiceEvent, ServiceInfo};
use std::collections::HashMap;
use std::time::{Duration, Instant};

pub const SERVICE: &str = "_zirah-remote._udp.local.";

pub fn announce(name: &str, id: &str, port: u16) -> Result<ServiceDaemon, String> {
    let d = ServiceDaemon::new().map_err(|e| e.to_string())?;
    let instance: String = name.chars().filter(|c| c.is_alphanumeric() || " -_'’".contains(*c)).take(50).collect();
    let instance = if instance.trim().is_empty() { "Zirah".to_string() } else { instance };
    let host = format!("zirah-remote-{}.local.", &id[..id.len().min(8)]);
    let props = [("id", id), ("v", "1")];
    let info = ServiceInfo::new(SERVICE, instance.trim(), &host, "", port, &props[..]).map_err(|e| e.to_string())?.enable_addr_auto();
    d.register(info).map_err(|e| e.to_string())?;
    Ok(d)
}

#[derive(Debug, Clone, serde::Serialize)]
pub struct Found {
    pub name: String,
    pub id: String,
    pub port: u16,
    pub addresses: Vec<String>,
}

/// What answers within `wait`
pub fn browse(wait: Duration) -> Vec<Found> {
    let Ok(d) = ServiceDaemon::new() else { return Vec::new() };
    let Ok(rx) = d.browse(SERVICE) else { return Vec::new() };
    let mut found: HashMap<String, Found> = HashMap::new();
    let until = Instant::now() + wait;
    while let Some(left) = until.checked_duration_since(Instant::now()) {
        match rx.recv_timeout(left) {
            Ok(ServiceEvent::ServiceResolved(info)) => {
                let id = info.get_property_val_str("id").unwrap_or("").to_string();
                let name = info.get_fullname().trim_end_matches(SERVICE).trim_end_matches('.').to_string();
                let mut addresses: Vec<String> = info.get_addresses().iter().map(|a| a.to_string()).collect();
                addresses.sort();
                found.insert(id.clone(), Found { name, id, port: info.get_port(), addresses });
            }
            Ok(_) => {}
            Err(_) => break,
        }
    }
    let _ = d.shutdown();
    let mut v: Vec<Found> = found.into_values().collect();
    v.sort_by(|a, b| a.name.cmp(&b.name));
    v
}
