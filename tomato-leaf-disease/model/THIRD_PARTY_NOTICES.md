# THIRD-PARTY NOTICES

## Original model project
The supplied repository includes a MIT License. See `LICENSE`.

## MobileNetV2 / ImageNet pretrained weights
The training code initializes `tf.keras.applications.MobileNetV2(weights="imagenet")`.
Check TensorFlow/Keras and the upstream pretrained-weight terms applicable to the version you redistribute.

## PlantVillage
The model was trained with the 10 tomato classes from PlantVillage. The Hugging Face card has listed CC BY-SA 3.0, but the dataset loader code itself notes that the license is assumed and should be verified. Confirm dataset-image permissions separately before public/commercial distribution.

## Core ML Tools
Apple Core ML Tools is a separate dependency used only to convert this model. Its own license and notices are not replaced by this project's MIT license.
