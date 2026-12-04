use moo::{prelude::*, MOO_MAJOR_VERSION, MOO_MINOR_VERSION};
use std::io::Cursor;

const FIXTURE: &[u8] = include_bytes!("test_data/v1_2_8086.MOO");

fn read(bytes: &[u8]) -> MooTestFile {
    MooTestFile::read(&mut Cursor::new(bytes)).unwrap()
}

fn write(file: &MooTestFile) -> Vec<u8> {
    let mut output = Cursor::new(Vec::new());
    file.write(&mut output, true).unwrap();
    output.into_inner()
}

#[test]
fn v12_preserves_pin_levels_bus_states_queues_and_flag_masks() {
    assert_eq!((MOO_MAJOR_VERSION, MOO_MINOR_VERSION), (1, 2));
    let file = read(FIXTURE);
    assert_eq!(file.version(), (1, 2));
    assert_eq!(write(&file), FIXTURE);
    let test = &file.tests()[0];
    assert_eq!(test.cycles().len(), 128);
    assert_eq!(test.initial_state().queue(), &[0xFB, 0x90]);
    assert_eq!(test.final_state().queue(), &[0x90]);
    match test.final_state().register_mask.as_ref().unwrap() {
        MooRegisters::Sixteen(mask) => assert_eq!(mask.flags(), Some(0x0FD5)),
        _ => panic!("Expected RMSK"),
    }
    for (pins, cycle) in test.cycles().iter().enumerate() {
        assert_eq!(cycle.pins0, pins as u8);
        assert_eq!(cycle.intr(), pins & 0x10 != 0);
        assert_eq!(cycle.nmi(), pins & 0x20 != 0);
        assert_eq!(cycle.busy(), pins & 0x40 != 0);
        assert_eq!(cycle.bus_state, (pins % 8) as u8);
    }
}

#[test]
fn legacy_bus_encoding_round_trips_without_changing_captured_pin_values() {
    let mut file = read(FIXTURE);
    for minor in [0, 1, 2] {
        file.set_version(Some(1), Some(minor));
        let encoded = write(&file);
        assert_eq!(write(&file), encoded); // Writing must not mutate the capture.
        let cycl = encoded.windows(4).position(|tag| tag == b"CYCL").unwrap();
        let legacy = [0, 1, 2, 5, 6, 3, 4, 7];
        for index in 0..file.tests()[0].cycles().len() {
            let expected = if minor < 2 { legacy[index % 8] } else { (index % 8) as u8 };
            assert_eq!(encoded[cycl + 12 + index * 15 + 11], expected);
        }
        file = read(&encoded);
        for (index, cycle) in file.tests()[0].cycles().iter().enumerate() {
            assert_eq!(cycle.bus_state, (index % 8) as u8);
        }
    }
    assert_eq!(write(&file), FIXTURE);
}

#[cfg(feature = "gzip")]
#[test]
fn compressed_v12_preserves_all_test_data() {
    let mut file = read(FIXTURE);
    file.set_compressed(true);
    let mut decoded = read(&write(&file));
    decoded.set_compressed(false);
    assert_eq!(write(&decoded), FIXTURE);
}
