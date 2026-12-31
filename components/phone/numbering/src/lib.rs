//! Local numbering data for the Phone agent. The provider decides whether
//! to use this path. No calls or lookups leave the process here.
use phonenumbers_rs::{
    format::{format_number, PhoneNumberFormat},
    parse,
    region_meta::metadata_for_region,
    short_number::{is_emergency_number, is_valid_short_number_for_region},
    validation::is_valid_number,
    CountryCodeSource,
};

fn expand(region: &str, digits: &str) -> Option<String> {
    if region.len() != 2
        || !region.bytes().all(|b| b.is_ascii_uppercase())
        || !(1..=40).contains(&digits.len())
        || !digits.bytes().all(|b| b.is_ascii_digit())
        || digits.starts_with("00")
    {
        return None;
    }
    let home = metadata_for_region(region)?;
    let parsed = parse(digits, Some(region), true).ok()?;
    if parsed.country_code_source == CountryCodeSource::FromNumberWithIdd
        || parsed.country_code != Some(home.country_code)
        || !is_valid_number(&parsed)
        || is_emergency_number(digits, region)
        || is_valid_short_number_for_region(&parsed, region)
    {
        return None;
    }
    let full = format_number(&parsed, PhoneNumberFormat::E164);
    let number = full.strip_prefix('+')?;
    ((1..=15).contains(&number.len()) && number.bytes().all(|b| b.is_ascii_digit())).then_some(full)
}

// Fixed-size values match dialplan.cpp. Neither side can retain a pointer
// into the other. An empty output tells the agent to keep the input.
#[repr(C)]
pub struct DialRequest {
    region: [u8; 2],
    digits: [u8; 40],
    len: u8,
}

#[repr(C)]
#[derive(Default)]
pub struct DialResult {
    number: [u8; 16],
    len: u8,
}

#[no_mangle]
pub extern "C" fn phone_expand_national(request: DialRequest) -> DialResult {
    let mut result = DialResult::default();
    let Some(bytes) = request.digits.get(..usize::from(request.len)) else {
        return result;
    };
    if let (Ok(region), Ok(digits)) = (
        std::str::from_utf8(&request.region),
        std::str::from_utf8(bytes),
    ) {
        if let Some(full) = expand(region, digits) {
            result.number[..full.len()].copy_from_slice(full.as_bytes());
            result.len = full.len() as u8;
        }
    }
    result
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn different_home_plans_and_significant_zeroes() {
        for (region, input, expected) in [
            ("US", "5015550123", "+15015550123"),
            ("TR", "5015550123", "+905015550123"),
            ("FR", "0612345678", "+33612345678"),
            ("IT", "0212345678", "+390212345678"),
            ("DE", "01711234567", "+491711234567"),
        ] {
            assert_eq!(expand(region, input).as_deref(), Some(expected));
        }
    }

    #[test]
    fn preserve_access_prefixes_service_codes_and_uncertain_numbers() {
        for (region, input) in [
            ("US", "0114930123456"),
            ("FR", "0033612345678"),
            ("DE", "+491711234567"),
            ("DE", "112"),
            ("US", "911"),
            ("DE", "*100#"),
            ("ZZ", "01711234567"),
            ("", "0612345678"),
            ("TR", "1"),
            ("DE", "01a23"),
            ("IT", ""),
        ] {
            assert_eq!(expand(region, input), None);
        }
    }

    #[test]
    fn check_lengths_on_both_sides_of_the_binding() {
        let mut request = DialRequest {
            region: *b"DE",
            digits: [0; 40],
            len: 11,
        };
        request.digits[..11].copy_from_slice(b"01711234567");
        let result = phone_expand_national(request);
        assert_eq!(&result.number[..usize::from(result.len)], b"+491711234567");
        for len in [0, 40, 41, 255] {
            let invalid = DialRequest {
                region: *b"DE",
                digits: [b'1'; 40],
                len,
            };
            assert_eq!(phone_expand_national(invalid).len, 0);
        }
    }
}
