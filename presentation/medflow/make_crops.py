"""Crops the full-window captures to the region each slide / video scene shows (1920-px-wide captures)."""
from pathlib import Path
from PIL import Image

CROPS = {
    "accueil_medecin": ("Q4_0_accueil.png", (0, 0, 1920, 420)),
    "accueil_manipulateur": ("accueil_manipulateur.png", (0, 0, 1920, 330)),
    "patient_dfg": ("Q4_1_patient.png", (30, 640, 1880, 980)),
    "patient_profil": ("Q4_1_patient_profil_renal.png", (30, 180, 1880, 720)),
    "ira_en_cours": ("N3_1_patient_dfg.png", (40, 180, 1860, 660)),
    "produit": ("Q4_2_produit.png", (20, 170, 1910, 800)),
    "allergie": ("Q8_2_produit.png", (20, 540, 1450, 1070)),
    "protocole": ("Q4_3_protocole.png", (0, 95, 1920, 1208)),
    "controle_avant": ("CORR_3_protocole_a_verifier.png", (20, 160, 1440, 800)),
    "controle_apres": ("CORR_3_protocole_corrige.png", (20, 160, 1440, 800)),
    "verification": ("Q4_4_verification_derogation.png", (20, 180, 1910, 1120)),
    "bloquante": ("Q8_4_verification.png", (20, 180, 1910, 640)),
    "code_avc": ("N2_4_verification_derogation.png", (20, 180, 1890, 1040)),
    "pourquoi": ("Q4_pourquoi_R-MED-01.png", None),
    "tracabilite": ("Q4_5_tracabilite.png", (10, 180, 1910, 1080)),
    "administration": ("administration.png", None),
    "connexion": ("connexion.png", None),
    "premiere": ("premiere_mise_en_service.png", None),
}

out = Path("assets/crops")
out.mkdir(parents=True, exist_ok=True)
for name, (src, box) in CROPS.items():
    im = Image.open(Path("assets") / src).convert("RGB")
    (im.crop(box) if box else im).save(out / f"{name}.png", optimize=True)
print(f"{len(CROPS)} crops written to {out}")
