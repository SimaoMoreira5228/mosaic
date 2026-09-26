import MosaicCore.Proofs.OwnsTys

namespace MosaicCore

def RefOf : Ty → Val → Prop
  | .sharedRef _, .sharedRef _ => True
  | .mutRef _, .mutRef _ => True
  | _, _ => False

theorem RefOf.isRef {t : Ty} {v : Val} (h : RefOf t v) : v.isRef = true := by
  cases t <;> cases v <;> simp_all [RefOf, Val.isRef]

def OwnsTysR (m : Mem) : List Ty → List Val → Cnt → Prop
  | [], [], n => n = 0
  | t :: ts, v :: vs, n =>
    (∃ n1 n2, Owns m t v n1 ∧ OwnsTysR m ts vs n2 ∧ n = n1 + n2) ∨
      (RefOf t v ∧ OwnsTysR m ts vs n)
  | _, _, _ => False

theorem OwnsTysR.toList {m : Mem} :
    ∀ {ts : List Ty} {vs : List Val} {n : Cnt}, OwnsTysR m ts vs n → OwnsList m vs n
  | [], [], n, h => h
  | t :: ts, v :: vs, n, h => by
    rcases h with ⟨n1, n2, h1, h2, hsum⟩ | ⟨hr, h2⟩
    · exact Or.inl ⟨t, n1, n2, h1, OwnsTysR.toList h2, hsum⟩
    · exact Or.inr ⟨hr.isRef, OwnsTysR.toList h2⟩
  | [], _ :: _, n, h => h.elim
  | _ :: _, [], n, h => h.elim

theorem OwnsTysR.frame {m m' : Mem} :
    ∀ {ts : List Ty} {vs : List Val} {n : Cnt}, OwnsTysR m ts vs n →
      (∀ b, 0 < n b → m' b = m b) → OwnsTysR m' ts vs n
  | [], [], n, h, _ => h
  | t :: ts, v :: vs, n, h, hm => by
    rcases h with ⟨n1, n2, h1, h2, hsum⟩ | ⟨hr, h2⟩
    · subst hsum
      exact Or.inl ⟨n1, n2, Owns.frame h1 (fun b hb => hm b (by simp; omega)),
        OwnsTysR.frame h2 (fun b hb => hm b (by simp; omega)), rfl⟩
    · exact Or.inr ⟨hr, OwnsTysR.frame h2 hm⟩
  | [], _ :: _, n, h, _ => h.elim
  | _ :: _, [], n, h, _ => h.elim

end MosaicCore
