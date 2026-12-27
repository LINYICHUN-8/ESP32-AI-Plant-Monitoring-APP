#!/usr/bin/env python3
"""
Export the bundled Tomato MobileNetV2 Keras model to an iPhone-ready Core ML
image classifier.

Input:
  - RGB image, square, 224 x 224 pixels
  - Pixel values are handled by Core ML ImageType (0..255); the model embeds
    MobileNetV2 preprocessing x / 127.5 - 1.

Output:
  - TomatoDiseaseClassifier.mlpackage
  - Core ML classifier outputs:
      classLabel: String (the top-1 label)
      classProbability: Dictionary[String, Double] (can be ignored by the UI)

This script does NOT crop or center the leaf. The iPhone app must provide a
square crop, as agreed by the project, before passing the image to Core ML.
"""

from __future__ import annotations

import argparse
import json
import platform
import sys
import warnings
from pathlib import Path

import numpy as np
import tensorflow as tf
from PIL import Image

try:
    import coremltools as ct
except ImportError as exc:
    raise SystemExit(
        "Missing coremltools. Install it with: pip install coremltools"
    ) from exc


HERE = Path(__file__).resolve().parent
MODEL_PATH = HERE / "model" / "plant_disease_subset.keras"
SOURCE_CLASSES_PATH = HERE / "model" / "class_names.json"
SAMPLES_DIR = HERE / "samples"

INPUT_NAME = "leaf_image"
INPUT_SIZE = 224

# The Keras model's original output order, copied from model/class_names.json.
# Keep this list in sync with the checkpoint; the script checks it before export.
EXPECTED_SOURCE_ORDER = [
    "Tomato___Bacterial_spot",
    "Tomato___Early_blight",
    "Tomato___Late_blight",
    "Tomato___Leaf_Mold",
    "Tomato___Septoria_leaf_spot",
    "Tomato___Spider_mites_Two-spotted_spider_mite",
    "Tomato___Target_Spot",
    "Tomato___Tomato_Yellow_Leaf_Curl_Virus",
    "Tomato___Tomato_mosaic_virus",
    "Tomato___healthy",
]

# Required app display order. We reorder the trained Dense layer's output
# columns so classLabel uses these exact labels in this exact order.
OUTPUT_SOURCE_ORDER = [
    "Tomato___healthy",
    "Tomato___Bacterial_spot",
    "Tomato___Early_blight",
    "Tomato___Late_blight",
    "Tomato___Leaf_Mold",
    "Tomato___Septoria_leaf_spot",
    "Tomato___Spider_mites_Two-spotted_spider_mite",
    "Tomato___Target_Spot",
    "Tomato___Tomato_mosaic_virus",
    "Tomato___Tomato_Yellow_Leaf_Curl_Virus",
]

OUTPUT_LABELS = [
    "healthy",
    "Bacterial_spot",
    "Early_blight",
    "Late_blight",
    "Leaf_Mold",
    "Septoria_leaf_spot",
    "Spider_mites",
    "Target_Spot",
    "Tomato_mosaic_virus",
    "Tomato_Yellow_Leaf_Curl_Virus",
]


def load_source_model():
    if not MODEL_PATH.exists():
        raise FileNotFoundError(f"Trained model not found: {MODEL_PATH}")
    if not SOURCE_CLASSES_PATH.exists():
        raise FileNotFoundError(f"Class list not found: {SOURCE_CLASSES_PATH}")

    source_classes = json.loads(SOURCE_CLASSES_PATH.read_text(encoding="utf-8"))
    if source_classes != EXPECTED_SOURCE_ORDER:
        raise ValueError(
            "The bundled class_names.json does not match the expected "
            "MobileNetV2 output order. Refusing to export with incorrect labels.\n"
            f"Found: {source_classes}"
        )

    model = tf.keras.models.load_model(MODEL_PATH, compile=False)
    if tuple(model.input_shape[1:]) != (INPUT_SIZE, INPUT_SIZE, 3):
        raise ValueError(f"Unexpected model input shape: {model.input_shape}")

    return model, source_classes


def build_inference_model(source_model, source_classes):
    """
    Rebuild only the inference path.

    The training model contains RandomFlip/RandomRotation/RandomZoom layers.
    They are augmentation-only and are no-ops during inference. We omit them
    to keep the exported graph simple. Dropout is also omitted because it is
    inactive when training=False.

    The model's original MobileNetV2 preprocessing is x / 127.5 - 1.
    It is placed inside the graph so the iOS app supplies ordinary RGB pixels.
    """
    base = next(
        (
            layer for layer in source_model.layers
            if isinstance(layer, tf.keras.Model)
            and layer.name.startswith("mobilenetv2")
        ),
        None,
    )
    if base is None:
        raise ValueError("Cannot find the MobileNetV2 backbone in the Keras model.")

    original_classifier = source_model.layers[-1]
    if not isinstance(original_classifier, tf.keras.layers.Dense):
        raise TypeError(
            "Expected the last Keras layer to be the trained Dense classifier; "
            f"found {type(original_classifier).__name__}."
        )
    if original_classifier.units != len(source_classes):
        raise ValueError(
            f"Expected {len(source_classes)} output units; "
            f"found {original_classifier.units}."
        )
    if original_classifier.activation.__name__ != "softmax":
        raise ValueError("Expected the final Dense layer to use softmax activation.")

    # Map requested output order to the original Dense output indices.
    output_indices = [source_classes.index(name) for name in OUTPUT_SOURCE_ORDER]
    kernel, bias = original_classifier.get_weights()

    image = tf.keras.Input(
        shape=(INPUT_SIZE, INPUT_SIZE, 3),
        dtype=tf.float32,
        name=INPUT_NAME,
    )

    # MobileNetV2 preprocess_input for raw 0..255 RGB:
    # (x / 127.5) - 1.0. Core ML ImageType itself uses neutral scale/bias.
    x = tf.keras.layers.Rescaling(
        scale=1.0 / 127.5,
        offset=-1.0,
        name="mobilenetv2_preprocess",
    )(image)

    x = base(x, training=False)
    x = tf.keras.layers.GlobalAveragePooling2D(
        name="global_average_pooling2d"
    )(x)

    classifier = tf.keras.layers.Dense(
        units=len(OUTPUT_LABELS),
        activation="softmax",
        name="tomato_disease_probabilities",
    )
    probabilities = classifier(x)

    # Reorder existing learned classifier weights; no retraining is performed.
    classifier.set_weights(
        [
            kernel[:, output_indices],
            bias[output_indices],
        ]
    )

    inference_model = tf.keras.Model(
        inputs=image,
        outputs=probabilities,
        name="tomato_mobilenetv2_coreml",
    )
    return inference_model, output_indices


def resize_like_training(image: Image.Image) -> np.ndarray:
    """
    Reproduce the repository's image resize path:
    RGB -> TensorFlow bilinear resize to 224x224, without antialiasing.
    The supplied PlantVillage samples are already square (256x256).
    """
    rgb = image.convert("RGB")
    pixels = np.asarray(rgb, dtype=np.float32)[None, ...]
    resized = tf.image.resize(
        pixels,
        size=(INPUT_SIZE, INPUT_SIZE),
        method="bilinear",
        antialias=False,
    )
    return resized.numpy()


def check_keras_equivalence(source_model, inference_model, output_indices):
    """Ensure the rebuilt inference graph matches the bundled model."""
    sample_paths = sorted(SAMPLES_DIR.glob("*.jpg"))
    if not sample_paths:
        warnings.warn("No sample images found; skipping Keras parity test.")
        return

    max_abs_diff = 0.0
    tested = 0
    for path in sample_paths:
        with Image.open(path) as image:
            batch = resize_like_training(image)

        original = source_model(batch, training=False).numpy()[0]
        expected = original[output_indices]
        actual = inference_model(batch, training=False).numpy()[0]

        diff = float(np.max(np.abs(expected - actual)))
        max_abs_diff = max(max_abs_diff, diff)
        if not np.allclose(expected, actual, rtol=1e-4, atol=2e-5):
            raise AssertionError(
                f"Keras inference graph mismatch on {path.name}; "
                f"max absolute probability difference={diff:.8f}"
            )
        tested += 1

    print(
        f"Keras parity check passed: {tested} images; "
        f"max |probability difference|={max_abs_diff:.8f}"
    )


def verify_coreml_on_macos(coreml_model, inference_model):
    """
    Core ML's Python predict() is available only on macOS. Compare top-1 label
    against the Keras inference model for the bundled sample photographs.
    """
    if platform.system() != "Darwin":
        print(
            "Skipped Core ML runtime prediction test: coremltools MLModel.predict "
            "requires macOS. Open the .mlpackage in Xcode and run the iPhone test."
        )
        return

    sample_paths = sorted(SAMPLES_DIR.glob("*.jpg"))
    if not sample_paths:
        print("No sample images found; skipped Core ML smoke test.")
        return

    mismatches = []
    for path in sample_paths:
        with Image.open(path) as image:
            batch = resize_like_training(image)
        # ImageType accepts a PIL RGB image. Convert the TensorFlow-resized
        # float image back to 8-bit RGB so Keras and Core ML see the same pixels.
        pixels = np.clip(np.rint(batch[0]), 0, 255).astype(np.uint8)
        input_image = Image.fromarray(pixels, mode="RGB")

        keras_probabilities = inference_model(
            pixels.astype(np.float32)[None, ...],
            training=False,
        ).numpy()[0]
        expected_label = OUTPUT_LABELS[int(np.argmax(keras_probabilities))]

        result = coreml_model.predict({INPUT_NAME: input_image})
        actual_label = result.get("classLabel")
        if actual_label != expected_label:
            mismatches.append(
                (path.name, expected_label, actual_label)
            )

    if mismatches:
        print("WARNING: Core ML top-1 differs from Keras on these samples:")
        for item in mismatches:
            print(f"  {item[0]}: Keras={item[1]}, CoreML={item[2]}")
        print(
            "Try exporting with --precision float32, then verify again. "
            "Also test on the target iPhone."
        )
    else:
        print(
            f"Core ML smoke test passed: top-1 labels matched Keras "
            f"on all {len(sample_paths)} sample images."
        )


def main():
    parser = argparse.ArgumentParser(
        description="Export the bundled Tomato MobileNetV2 model to Core ML."
    )
    parser.add_argument(
        "--out",
        default=str(HERE / "TomatoDiseaseClassifier.mlpackage"),
        help="Output .mlpackage directory.",
    )
    parser.add_argument(
        "--precision",
        choices=["float16", "float32"],
        default="float16",
        help="Core ML compute precision. Use float32 if FP16 changes top-1 results.",
    )
    parser.add_argument(
        "--ios",
        choices=["15", "16"],
        default="16",
        help="Minimum iOS deployment target for the ML Program.",
    )
    args = parser.parse_args()

    tf_ver = tuple(int(v) for v in tf.__version__.split(".")[:2])
    if tf_ver > (2, 12):
        warnings.warn(
            f"This project model was saved with TensorFlow 2.21 / Keras 3.15. "
            f"The current Core ML Tools dependency table lists TensorFlow 2.12 "
            f"as its latest tested TF 2 version. Your installed TensorFlow "
            f"is {tf.__version__}; conversion may work, but this combination "
            f"is outside Core ML Tools' stated tested range."
        )

    print(f"TensorFlow: {tf.__version__}")
    print("Keras:", getattr(tf.keras, "__version__", "bundled with TensorFlow"))
    print(f"Core ML Tools: {ct.__version__}")

    source_model, source_classes = load_source_model()
    inference_model, output_indices = build_inference_model(
        source_model, source_classes
    )
    check_keras_equivalence(source_model, inference_model, output_indices)

    image_input = ct.ImageType(
        name=INPUT_NAME,
        shape=(1, INPUT_SIZE, INPUT_SIZE, 3),
        color_layout=ct.colorlayout.RGB,
        # The Keras graph already performs x / 127.5 - 1.0.
        # Keep Core ML's image preprocessing neutral to avoid double scaling.
        scale=1.0,
        bias=[0.0, 0.0, 0.0],
    )
    classifier_config = ct.ClassifierConfig(OUTPUT_LABELS)

    deployment_target = (
        ct.target.iOS15 if args.ios == "15" else ct.target.iOS16
    )
    if args.ios == "15" and args.precision == "float16":
        raise SystemExit(
            "For a minimum iOS 15 target, use --precision float32. "
            "The default FP16 export targets iOS 16."
        )

    precision = (
        ct.precision.FLOAT16
        if args.precision == "float16"
        else ct.precision.FLOAT32
    )

    print("Converting to Core ML ML Program...")
    coreml_model = ct.convert(
        inference_model,
        source="tensorflow",
        convert_to="mlprogram",
        inputs=[image_input],
        classifier_config=classifier_config,
        minimum_deployment_target=deployment_target,
        compute_precision=precision,
    )

    coreml_model.author = "Tomato Leaf Doctor / MobileNetV2 adaptation"
    coreml_model.short_description = (
        "10-class tomato leaf image classifier. Input: square RGB 224x224."
    )
    coreml_model.version = "1.0"
    coreml_model.license = (
        "See the included LICENSE and THIRD_PARTY_NOTICES.md. "
        "Third-party data and pretrained-weight terms must be reviewed separately."
    )
    coreml_model.input_description[INPUT_NAME] = (
        "RGB square tomato-leaf image, 224 x 224 pixels. "
        "The calling app should center-crop to a square before inference."
    )
    coreml_model.output_description["classLabel"] = (
        "Top-1 predicted tomato-leaf category. Display this string in the app."
    )
    coreml_model.output_description["classProbability"] = (
        "Probability dictionary for the 10 classes. The app may ignore this "
        "when only the category label is required."
    )

    output_path = Path(args.out)
    if output_path.exists():
        if output_path.is_dir():
            import shutil
            shutil.rmtree(output_path)
        else:
            output_path.unlink()

    coreml_model.save(str(output_path))
    print(f"Saved Core ML model: {output_path}")
    print(f"Output labels: {OUTPUT_LABELS}")

    # Persist a simple contract for the iOS teammate.
    labels_json = [
        {
            "index": index,
            "label": label,
            "plantvillage_class": source_class,
        }
        for index, (label, source_class) in enumerate(
            zip(OUTPUT_LABELS, OUTPUT_SOURCE_ORDER)
        )
    ]
    output_labels_path = output_path.parent / "TomatoDiseaseClassifier_labels.json"
    output_labels_path.write_text(
        json.dumps(labels_json, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )
    print(f"Saved label mapping: {output_labels_path}")

    verify_coreml_on_macos(coreml_model, inference_model)


if __name__ == "__main__":
    main()
