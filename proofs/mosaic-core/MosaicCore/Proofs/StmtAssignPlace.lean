import MosaicCore.Proofs.StmtAssignVar

namespace MosaicCore

theorem run_assign_place (sigs : List Sig) (σ σ' : AState) (live : List Var) (target : Place)
    (value : Expr) (hb : value.fragOK sigs = true) (hv : ∀ x, target ≠ .var x)
    (h : checkAssign sigs σ live target value = .ok σ') :
    RunSpec sigs σ σ' (.assign target value) := by
  obtain ⟨t, info, ht, ha, hty, hav, hlin, hσ'⟩ := assign_place_inv hv h
  intro c rest fl hI hres
  have hR := hI.noRefs hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', hfr⟩ :=
    eval_okF sigs value σ (target.root :: live) [] t ht hb (c.withKs rest) [target.root] envC fl
      hE hN (hA.withKs rest) (hR.withKs rest)
  have hN' := nodup_of_env hE hE' hN
  let c0 := c.withKs rest
  let c1 := (c0.withMN p.mem p.next).withKs rest
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hE' hR.2
  have hle' : ∀ y, envC' y + fl y + nv y + nc y ≤ 1 := fun y => by
    have := hA'.le y
    simpa using this
  obtain ⟨r, old, nold, ctx, hres1, hrd, hownold, hsum, hcell, hhole⟩ :=
    place_slot (c := c1) hE' hN' (fun y => by have := hle' y; omega) target info ha hav
  have hle : ∀ y, ctx y + nold y + fl y + nv y + nc y ≤ 1 := fun y => by
    have := hle' y
    rw [hsum] at this
    simpa using this
  have hrefs : p.value.refs = [] := Owns.refs hown
  have hacc := accessRef_ok hR1 hres1 [] .exclusive
  have hdef : step sigs (c.withKs (Task.run (.assign target value) :: rest)) =
      (evalExpr sigs c0 [target.root] [] value).bind fun p =>
        (accessRef ((c0.withMN p.mem p.next).withKs rest) [] p.value.refs .exclusive target).bind
          fun r => (p.mem.read r).bind fun old =>
            some (((c0.withMN p.mem p.next).withKs rest).withKs
              (p.consumed.map Task.consumeVal ++ Task.dropVal old :: Task.storeVal r p.value ::
                rest)) := rfl
  have hstep : step sigs (c.withKs (Task.run (.assign target value) :: rest)) =
      some (c1.withKs (p.consumed.map Task.consumeVal ++ Task.dropVal old ::
        Task.storeVal r p.value :: rest)) := by
    rw [hdef, hev]
    simp only [Option.bind_some, hrefs]
    rw [hacc]
    simp only [Option.bind_some]
    have hrd' : p.mem.read r = some old := hrd
    rw [hrd']
    rfl
  let m3 := (p.mem.erase nc).erase nold
  have hm3 : ∀ y, nold y = 0 → nc y = 0 → m3 y = p.mem y := fun y h1 h2 => by
    simp [m3, h1, h2]
  have hag : ∀ y, 0 < ctx y → m3 y = p.mem y := fun y hy => by
    have := hle y
    exact hm3 y (by omega) (by omega)
  have hownF : Owns m3 info.ty p.value nv := by
    rw [hty]
    exact Owns.frame hown (fun y hy => by
      have := hle y
      exact hm3 y (by omega) (by omega))
  obtain ⟨m1, hwr, hEnew⟩ := hhole m3 hag p.value nv hownF (fun y hy => by
    have := hle y; omega)
  have hph := assign_phases sigs c1 p.consumed nc old info.ty nold r p.value m1 rest hcons hR1
    (fun b => by have := hle b; simp; omega) (Or.inr ⟨hownold, hlin⟩) hwr
  have hEfin : EnvOK m1 σ' c.env (ctx + nv) := by
    rcases hσ' with rfl | ⟨L, rfl⟩
    · exact hEnew
    · exact EnvOK.update_keep info.root (fun j => { j with loans := L j })
        (fun j => ⟨rfl, rfl⟩) hEnew
  refine ⟨(c0.withMN p.mem p.next).withMem m1, Reaches.step hstep hph, ?_, rfl, rfl, rfl, ?_⟩
  · refine ⟨ctx + nv, hEfin, nodup_of_env hE hEfin hN, ?_⟩
    have hb1 : Acct ((c0.withMN p.mem p.next).withMem (p.mem.erase nc))
        (envC' + fl + nv) := hA'.erase rfl rfl
    have hb2 : Acct ((c0.withMN p.mem p.next).withMem m3) (ctx + fl + nv) :=
      (hb1.congr (Cnt.ext fun y => by simp [hsum] <;> omega)).erase rfl rfl
    have hb3 := hb2.rewrite (c' := (c0.withMN p.mem p.next).withMem m1)
      (fun b => Mem.write_isSome hwr b) rfl
    exact hb3.congr (Cnt.ext fun y => by simp <;> omega)
  · intro b hb
    have := hle b
    have hba : b ≠ r.addr := fun e => by rw [e] at hb; have := hle r.addr; omega
    show m1 b = c.mem b
    rw [Mem.write_other hwr hba, hm3 b (by omega) (by omega)]
    exact hfr b hb

end MosaicCore
