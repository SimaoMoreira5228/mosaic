import MosaicCore.Proofs.Fragment

namespace MosaicCore

def Step.toP : Step → PStep
  | .fst => .fst
  | .snd => .snd

def Place.flatPath : Place → List Step
  | .var _ => []
  | .fst inner => inner.flatPath ++ [Step.fst]
  | .snd inner => inner.flatPath ++ [Step.snd]
  | .deref _ => []

theorem resolve_flat (c : Config) (live : List (Mode × Ref)) :
    ∀ p : Place, p.flat = true →
      resolve c live p = (c.env.lookup p.root).map fun a => (⟨a, p.flatPath⟩, false)
  | .var x, _ => by simp [resolve, Place.root, Place.flatPath]
  | .fst q, h => by
    have ih := resolve_flat c live q h
    simp [resolve, ih, Place.root, Place.flatPath, Option.map_map, Function.comp_def]
  | .snd q, h => by
    have ih := resolve_flat c live q h
    simp [resolve, ih, Place.root, Place.flatPath, Option.map_map, Function.comp_def]
  | .deref q, h => by simp [Place.flat] at h

theorem analyze_flat (σ : AState) :
    ∀ (p : Place) (info : PInfo), p.flat = true → analyze σ p = .ok info →
      info.root = p.root ∧ info.direct = true ∧ info.writable = true ∧
        info.locs = [⟨Root.frame p.root, p.flatPath.map Step.toP⟩]
  | .var x, info, _, h => by
    cases hl : σ.lookup x with
    | none => simp [analyze, hl] at h
    | some i =>
      simp only [analyze, hl] at h
      have h' := Except.ok.inj h
      subst h'
      simp [Place.root, Place.flatPath]
  | .fst q, info, hf, h => by
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok iq =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · have h' := Except.ok.inj h
        subst h'
        obtain ⟨h1, h2, h3, h4⟩ := analyze_flat σ q iq hf hq
        simp [h1, h2, h3, h4, Loc.extend, Place.root, Place.flatPath, Step.toP]
      · simp at h
  | .snd q, info, hf, h => by
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok iq =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · have h' := Except.ok.inj h
        subst h'
        obtain ⟨h1, h2, h3, h4⟩ := analyze_flat σ q iq hf hq
        simp [h1, h2, h3, h4, Loc.extend, Place.root, Place.flatPath, Step.toP]
      · simp at h
  | .deref q, info, hf, h => by simp [Place.flat] at hf

end MosaicCore
