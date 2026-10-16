import MosaicCore.Proofs.BorrowCover

namespace MosaicCore

def Mode.handle : Mode → Ref → Val
  | .shared, r => .sharedRef r
  | .exclusive, r => .mutRef r

theorem borrow_inv (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (mode : Mode) (p : Place) (tr : Typed)
    (h : checkExpr sigs σ live held (.borrow mode p) = .ok tr) :
    ∃ info, analyze σ p = .ok info ∧ (∃ i, σ.lookup info.root = some i ∧ i.init = .avail) ∧
      loansConflict σ live held mode info.locs (if info.direct then none else some info.root) =
        false ∧
      tr.state = σ ∧
      (mode = Mode.shared → tr.ty = Ty.sharedRef info.ty) ∧
      (mode = Mode.exclusive → tr.ty = Ty.mutRef info.ty) ∧
      tr.loans = info.locs.map fun l => ({ loc := l, mode := mode } : Loan) := by
  unfold checkExpr at h
  simp only [Except.bind_eq_ok', requireAvail_ok, require_ok, requireFree_ok, pure_ok] at h
  obtain ⟨info, ha, _, hav, _, _, _, _, _, hfree, rfl⟩ := h
  refine ⟨info, ha, hav, by simpa using hfree, rfl, ?_, ?_, rfl⟩
  · intro hm; subst hm; rfl
  · intro hm; subst hm; rfl

theorem mem_unionLoans {a b : List Loan} {l : Loan} : l ∈ unionLoans a b ↔ l ∈ a ∨ l ∈ b := by
  simp [unionLoans, List.mem_eraseDups]

theorem borrow_item (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan)
    (mode : Mode) (p : Place) (a : Typed) (hf : p.flat = true)
    (ha : checkExpr sigs σ live held (.borrow mode p) = .ok a) (c : Config) (later : List Var)
    (envC fl : Cnt) (H : List (Mode × Ref)) (hE : EnvOK c.mem σ c.env envC) (hN : NodupKeys σ)
    (hA : Acct c (envC + fl)) (hR : NoRefs c) (hC : Cover c H held) :
    ∃ r, evalExpr sigs c later H (.borrow mode p) =
        some ⟨mode.handle r, c.mem, c.next, []⟩ ∧
      c.env.lookup p.root = some r.addr ∧ r.path = p.flatPath ∧
      a.loans = [⟨⟨Root.frame p.root, r.path.map Step.toP⟩, mode⟩] := by
  obtain ⟨info, hinfo, hav, hfree, hst, htys, htye, hloans⟩ := borrow_inv sigs σ live held mode p a ha
  obtain ⟨hroot, hdirect, _, hlocs⟩ := analyze_flat σ p info hf hinfo
  obtain ⟨addr, w, nw, hlook, hrd, hown⟩ := flat_access hE hN hA hf hinfo hav
  have hfree' : loansConflict σ live held mode
      [⟨Root.frame p.root, p.flatPath.map Step.toP⟩] none = false := by
    rw [hdirect, hlocs] at hfree
    simpa using hfree
  have hno := cover_no_conflict hE (fun y => by have := hA.le y; simp at this; omega) hC hlook
    mode live hfree'
  have hacc := accessRef_flat hR hf hlook later H mode hno
  refine ⟨⟨addr, p.flatPath⟩, ?_, hlook, rfl, ?_⟩
  · cases mode <;> simp [Mode.handle, evalExpr, hacc, hrd, Owns.whole hown, ensure]
  · rw [hloans, hlocs]
    simp

end MosaicCore
