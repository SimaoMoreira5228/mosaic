import MosaicCore.Proofs.ScalarInv
import MosaicCore.Proofs.FlatPlace
import MosaicCore.Proofs.OwnsUpdate

namespace MosaicCore

def Ty.refTarget : Ty → Option (Mode × Ty)
  | .sharedRef t => some (Mode.shared, t)
  | .mutRef t => some (Mode.exclusive, t)
  | _ => none

def ValOwn (m : Mem) (ty : Ty) (w : Val) (n : Cnt) : Prop :=
  match ty.refTarget with
  | some (md, _) => (∃ r, w = md.handle r) ∧ n = 0
  | none => Owns m ty w n

def CellOwn (m : Mem) (ty : Ty) (a : Addr) (n : Cnt) : Prop :=
  ∃ w nin, m a = some w ∧ ValOwn m ty w nin ∧ n = Cnt.one a + nin

def CoverAt (c : Config) (σ : AState) (T : Ty) (H : List (Mode × Ref)) (loans : List Loan) :
    Prop :=
  ∀ h ∈ H, ∃ l ∈ loans, l.mode = h.1 ∧ ∃ x j, l.loc = ⟨Root.frame x, h.2.path.map Step.toP⟩ ∧
    c.env.lookup x = some h.2.addr ∧ σ.lookup x = some j ∧ j.ty.at h.2.path = some T

theorem ValOwn.frame {m m' : Mem} {ty : Ty} {w : Val} {n : Cnt} (h : ValOwn m ty w n)
    (hm : ∀ b, 0 < n b → m' b = m b) : ValOwn m' ty w n := by
  unfold ValOwn at h ⊢
  cases hr : ty.refTarget with
  | none =>
    rw [hr] at h
    exact Owns.frame h hm
  | some p =>
    rw [hr] at h
    exact h

theorem ValOwn.live {m : Mem} {ty : Ty} {w : Val} {n : Cnt} (h : ValOwn m ty w n) :
    ∀ b, 0 < n b → (m b).isSome = true := by
  unfold ValOwn at h
  cases hr : ty.refTarget with
  | none =>
    rw [hr] at h
    exact Owns.live h
  | some p =>
    rw [hr] at h
    intro b hb
    rw [h.2] at hb
    simp at hb

theorem ValOwn.refs {m : Mem} {ty : Ty} {w : Val} {n : Cnt} (h : ValOwn m ty w n)
    (hr : ty.refTarget = none) : w.refs = [] := by
  unfold ValOwn at h
  rw [hr] at h
  exact Owns.refs h

theorem CellOwn.frame {m m' : Mem} {ty : Ty} {a : Addr} {n : Cnt} (h : CellOwn m ty a n)
    (hm : ∀ b, 0 < n b → m' b = m b) : CellOwn m' ty a n := by
  obtain ⟨w, nin, hw, hv, rfl⟩ := h
  refine ⟨w, nin, by rw [hm a (by simp; omega)]; exact hw, hv.frame fun b hb => hm b ?_, rfl⟩
  simp only [Cnt.add_apply]
  omega

theorem CellOwn.live {m : Mem} {ty : Ty} {a : Addr} {n : Cnt} (h : CellOwn m ty a n) :
    ∀ b, 0 < n b → (m b).isSome = true := by
  obtain ⟨w, nin, hw, hv, rfl⟩ := h
  intro b hb
  simp only [Cnt.add_apply, Cnt.one_apply] at hb
  by_cases hba : b = a
  · subst hba
    simp [hw]
  · exact hv.live b (by simpa [hba] using hb)

theorem CellOwn.root {m : Mem} {ty : Ty} {a : Addr} {n : Cnt} (h : CellOwn m ty a n) :
    0 < n a := by
  obtain ⟨w, nin, _, _, rfl⟩ := h
  simp
  omega

end MosaicCore
