//! Progress for KVM changes is separate from the AMS authenticator.
//! The original node RPC is the sole completion signal.
use serde_json::{json, Value};

pub fn notice(payload: &Value) -> Option<Value> {
    let body: Value = serde_json::from_str(payload.get("body")?.as_str()?).ok()?;
    let action = body.get("action")?.as_str()?;
    let target = body.get("target")?.as_str()?;
    let mode = body.get("mode")?.as_str()?;
    if !matches!(action, "admit" | "remove")
        || target.is_empty()
        || !matches!(mode, "owner" | "approval" | "manager" | "code")
    {
        return None;
    }
    Some(json!({"action": action, "target": target, "mode": mode}))
}

pub fn check_custody(status: &Value) -> Result<(), String> {
    if status["no_fleet"] == true {
        return Err("This computer is no longer in a fleet. Refresh AllMyStuff.".into());
    }
    match status["enrolled"].as_bool() {
        Some(false) => Ok(()),
        Some(true) => Err(
            "This fleet uses an external authenticator. Unclaim the KVM in AllMyStuff and enter the code there.".into(),
        ),
        None => Err("Unable to verify fleet security. Unclaim the KVM in AllMyStuff.".into()),
    }
}

pub fn claim_sent(result: &Value) -> Result<(), String> {
    match result {
        Value::Null => Ok(()),
        Value::String(s) if s == "confirm_public" => Err(
            "This device needs confirmation on a public mesh. Review the claim in AllMyStuff."
                .into(),
        ),
        _ => Err("Unexpected claim response. Check the device in AllMyStuff.".into()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_roster_progress_reaches_support() {
        for action in ["admit", "remove"] {
            for mode in ["approval", "manager", "code", "owner"] {
                let mut challenge = json!({"target":"kvm", "action":action, "mode":mode});
                let expected = challenge.clone();
                challenge["nonce"] = json!("private");
                challenge["mesh"] = json!({"payload":"signed action"});
                challenge["requester"] = json!("another device");
                assert_eq!(
                    notice(&json!({"body":challenge.to_string()})),
                    Some(expected)
                );
            }
        }
        for body in [
            json!({"target":"kvm","action":"owner","mode":"approval"}),
            json!({"target":"kvm","action":"admit","mode":"other"}),
            json!({"action":"admit","mode":"manager"}),
        ] {
            assert!(notice(&json!({"body":body.to_string()})).is_none());
        }
        assert!(notice(&json!({"body":"invalid"})).is_none());
    }

    #[test]
    fn never_attempt_a_release_with_missing_legacy_credentials() {
        assert!(check_custody(&json!({"enrolled":false})).is_ok());
        for status in [
            json!({"enrolled":true}),
            json!({}),
            json!({"enrolled":"false"}),
            json!({"enrolled":false,"no_fleet":true}),
        ] {
            assert!(check_custody(&status).is_err());
        }
    }

    #[test]
    fn only_a_sent_claim_counts_as_success() {
        assert!(claim_sent(&Value::Null).is_ok());
        assert!(claim_sent(&json!("confirm_public")).is_err());
        assert!(claim_sent(&json!(false)).is_err());
    }
}
